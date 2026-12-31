"""Keeps the launcher's Visual Pinball tables: finds out what the user's files are, says what is missing, converts what is
new or was made by an older converter. The launcher's "Visual Pinball" screen runs it and shows what it writes.

    python3 library.py BASE_FOLDER [--again ID]     look at the files, convert what needs it (ID: also when up to date)
    python3 library.py BASE_FOLDER --forget ID      delete the kept .vpx of a table; one in the user's folders stays, but is left alone

BASE_FOLDER/VPX tables/            the user's tables, backglasses and ROM sets (the launcher copies dropped files here)
BASE_FOLDER/VPX tables/_data/      state.txt (for the launcher), library.json (what was converted from what, by which
                                   version of the converter), ready/ID (finished tables, the launcher moves them to tables/)
BASE_FOLDER/VPX tables/_data/folders.txt   folders of the user's to read from as well, one a line: nothing in them is copied
                                   or changed. Tables of ours are converted from there by themselves, others when asked to.
Files in "Put game files here" are used too: they are copied, never changed. Nothing is sent anywhere.
"""
import difflib
import hashlib
import json
import os
import re
import shutil
import sys
import tempfile
import threading
import time
import traceback
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))  # a folder, or the .pyz the release carries
sys.path.insert(0, HERE)
from recipes import RECIPES

SHARED = ['builder.py', 'parts.py', 'partout.py', 'scene.py', 'vpxfile.py']
RESERVED = {'ALIEN', 'HERO', 'MAD', 'CADET', 'DRAGON', 'PIRATES', 'PINBALL', 'TABLE', 'DEMO'} | {r['id'] for r in RECIPES}


def source(name):
    """a file of the converter"""
    if zipfile.is_zipfile(HERE):
        with zipfile.ZipFile(HERE) as z:
            data = z.read(name)
    else:
        with open(os.path.join(HERE, *name.split('/')), 'rb') as f:
            data = f.read()
    return data.replace(b'\r\n', b'\n')


def parts_of(recipe):
    """the converter's files a table depends on"""
    if recipe is None:
        return SHARED + ['convert.py']
    if isinstance(recipe['build'], tuple):
        return SHARED + ['convert.py', 'wiring/' + recipe['build'][1]]
    return SHARED + [recipe['build'] + '.py', recipe['build'].replace('build_', '') + '_scene.py']


def version_of(recipe):
    digest = hashlib.sha256()
    for name in parts_of(recipe):
        digest.update(source(name))
    return digest.hexdigest()[:16]


def roms_of(recipe):
    if 'roms' in recipe:
        return recipe['roms']
    if not recipe.get('rom'):
        return []
    lines = [line.split('#')[0].split() for line in source('wiring/' + recipe['build'][1]).decode('utf-8').split('\n')]
    return [name for line in lines if line and line[0] in ('cpu', 'display', 'sound') for name in line[1:]]


def stamp(path):
    s = os.stat(path)
    return '%d %d' % (s.st_size, int(s.st_mtime))


def script_and_name(path):
    """the script and the table's own name, without reading the whole file"""
    import olefile
    import vpxfile
    with olefile.OleFileIO(path) as ole:
        code = next((body for tag, body in vpxfile.records(ole.openstream('GameStg/GameData').read()) if tag == 'CODE'), b'')
        name = ''
        if ole.exists('TableInfo/TableName'):
            name = ole.openstream('TableInfo/TableName').read().decode('utf-16-le', 'ignore').strip('\0 ')
    return code.decode('latin1'), name


def clean(text):
    return re.sub(r'\s+', ' ', re.sub(r'[\t\r\n]', ' ', str(text))).strip()


class Library:
    def __init__(self, base):
        self.base = os.path.abspath(base)
        self.home = os.path.join(self.base, 'VPX tables')
        self.data = os.path.join(self.home, '_data')
        self.ready = os.path.join(self.data, 'ready')
        os.makedirs(self.ready, exist_ok=True)
        try:
            with open(os.path.join(self.data, 'library.json'), encoding='utf-8') as f:
                self.known = json.load(f)
        except (OSError, ValueError):
            self.known = {}
        # what each file is; what is in a zip; zips already unpacked; what was converted; tables in the user's folders
        # that were asked for (True) or removed (False)
        for part in ('files', 'zips', 'taken', 'made', 'wanted'):
            self.known.setdefault(part, {})
        try:
            with open(os.path.join(self.data, 'folders.txt'), encoding='utf-8') as f:
                self.folders = [line.strip() for line in f if line.strip()]
        except OSError:
            self.folders = []
        self.rows, self.others, self.progress = [], [], None

    def save(self):
        self.write('library.json', json.dumps(self.known, indent=1, ensure_ascii=False))

    def write(self, name, text):
        path = os.path.join(self.data, name)
        with open(path + '.new', 'w', encoding='utf-8', newline='\n') as f:
            f.write(text)
        for _ in range(20):  # Windows refuses while the launcher has it open
            try:
                return os.replace(path + '.new', path)
            except PermissionError:
                time.sleep(0.05)

    def tell(self):
        """state.txt. T: a table (id, title, maker, state, message, vpx, ROM set); F: another file (name, message); P: progress"""
        lines = ['P\t%.3f\t%s' % self.progress] if self.progress else []
        lines += ['\t'.join(['T'] + [clean(row.get(k, '')) for k in ('id', 'title', 'maker', 'state', 'message', 'vpx', 'rom', 'where')])
                  for row in self.rows]
        lines += ['\t'.join(['F', clean(name), clean(message)]) for name, message in self.others]
        self.write('state.txt', '\n'.join(lines + ['END', '']))

    # ---- the user's files ----

    def files(self, folder):
        for root, folders, names in os.walk(folder):
            folders[:] = sorted(f for f in folders if os.path.join(root, f) not in (self.data, os.path.join(folder, 'Unpacked tables')))
            for name in sorted(names):
                if not name.endswith('.part'):  # the launcher is still copying it
                    yield os.path.join(root, name)

    def free_name(self, name):
        name = re.sub(r'[<>:"/\\|?*\x00-\x1f]', '_', os.path.basename(name.replace('\\', '/')))
        stem, end = os.path.splitext(name)
        n, path = 1, os.path.join(self.home, name)
        while os.path.exists(path):
            n += 1
            path = os.path.join(self.home, '%s (%d)%s' % (stem, n, end))
        return path

    def keep(self, name, reader, size, when=''):
        """copies an open file into VPX tables, unless the same one is there"""
        same = os.path.join(self.home, os.path.basename(name.replace('\\', '/')))
        if os.path.exists(same) and os.path.getsize(same) == size:
            return
        path = self.free_name(name)
        with open(path + '.part', 'wb') as f:
            shutil.copyfileobj(reader, f, 1 << 20)
        os.replace(path + '.part', path)

    def take_in(self):
        """unpacks packs (a zip with a .vpx in it, and ROM sets in that), and copies what lies in "Put game files here" """
        drop = os.path.join(self.base, 'Put game files here')
        wanted = {n.lower() for r in RECIPES for n in roms_of(r)}
        for path in list(self.files(self.home)) + list(self.files(drop)):
            end, ours = path.lower()[-4:], path.startswith(self.home + os.sep)
            mark = os.path.relpath(path, self.base)
            if end not in ('.zip', '.vpx', '.b2s') and not path.lower().endswith('.directb2s') or self.known['taken'].get(mark) == stamp(path):
                continue
            done = True
            try:
                if end == '.zip':
                    with zipfile.ZipFile(path) as z:
                        inside = [i for i in z.infolist() if not i.is_dir()]
                        names = [i.filename.lower() for i in inside]
                        if any(n.endswith('.vpx') for n in names):
                            for i in inside:
                                if i.filename.lower().endswith(('.vpx', '.directb2s', '.zip')):
                                    with z.open(i) as f:
                                        self.keep(i.filename, f, i.file_size)
                            if ours:
                                done = None  # the copy the launcher made of the pack is not needed any more
                        elif not ours and any(os.path.basename(n) in wanted for n in names):
                            with open(path, 'rb') as f:
                                self.keep(path, f, os.path.getsize(path))
                elif not ours:
                    with open(path, 'rb') as f:
                        self.keep(path, f, os.path.getsize(path))
            except (OSError, RuntimeError, NotImplementedError, zipfile.BadZipFile) as e:
                print('%s: %s' % (path, e))
                done = False
            if done is None:
                os.remove(path)
            elif done:
                self.known['taken'][mark] = stamp(path)

    def look(self):
        """what the files are: self.tables [(path, info)], self.sets {zip: {file: member}}, self.loose {file: path}, self.glasses"""
        self.tables, self.loose, self.glasses, self.sets, self.others = [], {}, [], {}, []
        fresh, zips = {}, {}
        wanted = {n.lower() for r in RECIPES for n in roms_of(r)}
        paths = list(self.files(self.home))
        for folder in self.folders:
            if os.path.isdir(folder):
                paths += [p for p in self.files(folder) if not p.startswith(self.base + os.sep)]
            else:
                self.others.append((folder, 'This folder can not be reached right now.'))
        for path in dict.fromkeys(paths):
            ours, low = path.startswith(self.home + os.sep), path.lower()
            name = os.path.relpath(path, self.home) if ours else path
            if not ours and not low.endswith(('.vpx', '.directb2s', '.zip')) and os.path.basename(low) not in wanted:
                continue
            try:
                mark = stamp(path)
            except OSError:
                continue
            if low.endswith('.vpx'):
                before = self.known['files'].get(name, {})
                if before.get('stamp') != mark:
                    before = {'stamp': mark, 'added': time.time()}
                    try:
                        script, title = script_and_name(path)
                        plain = '\n'.join(line.split("'")[0] for line in script.replace('\r\n', '\n').split('\n'))
                        before['games'] = list(dict.fromkeys(re.findall(r'cGameName\s*=\s*"([^"]+)"', plain, re.I)))[:8]
                        before['title'] = clean(title)
                        before['machine'] = bool(re.search(r'VPinMAME\.Controller|LoadVPM|vpmInit', plain, re.I))
                    except Exception as e:
                        print('%s: %r' % (name, e))
                        before['broken'] = True
                fresh[name] = before
                self.tables.append((path, before))
            elif low.endswith('.directb2s'):
                self.glasses.append(path)
            elif low.endswith('.zip'):
                members = self.known['zips'].get(path, {})
                if members.get('stamp') != mark:
                    try:
                        with zipfile.ZipFile(path) as z:
                            names = [i.filename for i in z.infolist() if not i.is_dir()]
                    except (OSError, zipfile.BadZipFile):
                        if ours:
                            self.others.append((name, 'This zip is damaged or was not copied fully. Drop it in again.'))
                        continue
                    # from a folder with every ROM set there is, only what a table here can use
                    members = {'stamp': mark, 'names': names if ours else [n for n in names if os.path.basename(n).lower() in wanted]}
                zips[path], members = members, members['names']
                self.sets[path] = {os.path.basename(m).lower(): m for m in members}
            elif low.endswith('.vpt'):
                self.others.append((name, 'An old Visual Pinball 9 table. Only .vpx tables can be converted.'))
            elif low.endswith(('.7z', '.rar')):
                self.others.append((name, 'Unpack it first, then drop in what was inside.'))
            else:
                self.loose.setdefault(os.path.basename(low), path)
        self.known['files'], self.known['zips'] = fresh, zips

    def find_roms(self, recipe):
        """{file: (where, member)} of a recipe's ROM files, first from the set with the right name"""
        sets = sorted(self.sets, key=lambda p: not re.match(re.escape(recipe['rom']) + r'(\W|$)', os.path.basename(p), re.I))
        if recipe.get('common'):
            sets = [p for p in sets if re.match(re.escape(recipe['rom']) + r'(\W|$)', os.path.basename(p), re.I)]
        found = {}
        for name in roms_of(recipe):
            where = next((p for p in sets if name.lower() in self.sets[p]), None)
            if where:
                found[name] = (where, self.sets[where][name.lower()])
            elif name.lower() in self.loose and not recipe.get('common'):
                found[name] = (self.loose[name.lower()], None)
        return found

    def installed(self, name):
        for folder in [os.path.join(self.ready, name)] + [os.path.join(self.base, 'tables', f) for f in self.table_folders]:
            try:
                if any(n.upper() == name + '.DAT' for n in os.listdir(folder)):
                    return True
            except OSError:
                pass
        return False

    def generic_id(self, name, info):
        if info.get('id'):
            return info['id']
        words = re.sub(r'\(.*?\)|\[.*?\]|\bv?\d+(\.\d+)+\w*', ' ', name)
        stem = re.sub(r'[^A-Z0-9]', '', words.upper())[:12] or 'VPXTABLE'
        taken = RESERVED | {i.get('id') for i in self.known['files'].values()}
        n, found = 1, stem
        while found in taken or self.installed(found):
            n += 1
            found = stem[:10] + str(n)
        info['id'] = found
        return found

    def sort_out(self):
        """a row for each table: what it is, what it needs, whether it is up to date"""
        try:
            self.table_folders = [f for f in os.listdir(os.path.join(self.base, 'tables')) if not f.startswith('_')]
        except OSError:
            self.table_folders = []
        self.rows, by_id, used = [], {}, set()
        for path, info in sorted(self.tables, key=lambda t: -t[1]['added']):
            ours = path.startswith(self.home + os.sep)
            name = os.path.relpath(path, self.home) if ours else path
            stem = os.path.splitext(os.path.basename(name))[0]
            if info.get('broken'):
                self.rows.append(dict(id='', title=stem, state='failed', vpx=name, path=path, message='Not a Visual Pinball X table, or not copied fully.'))
                continue
            recipe = next((r for r in RECIPES if any(re.fullmatch(r['script'], g, re.I) for g in info['games'])), None)
            row = dict(recipe=recipe, path=path, vpx=name if ours else os.path.basename(path), info=info, message='', where='' if ours else 'folder')
            if recipe:
                row.update(id=recipe['id'], title=recipe['title'], maker=recipe['maker'], rom='')
            else:
                row.update(id=self.generic_id(stem, info), title=clean(re.sub(r'_', ' ', stem)), maker='Visual Pinball table')
            if row['id'] in by_id:
                if not ours:
                    continue
                self.others.append((name, 'Another version of %s. The one added last is used: %s' % (row['title'], by_id[row['id']]['vpx'])))
                continue
            by_id[row['id']] = row
            self.rows.append(row)
            self.check(row, used)
        for recipe in RECIPES:
            if recipe['id'] not in by_id and self.installed(recipe['id']):
                self.rows.append(dict(id=recipe['id'], title=recipe['title'], maker=recipe['maker'], state='kept',
                                      message='In your library. Drop its .vpx%s here once and it stays up to date by itself.' %
                                      (' and ROM set (%s.zip)' % recipe['rom'] if recipe.get('rom') else '')))
        for path, inside in self.sets.items():
            if path in used or not path.startswith(self.home + os.sep):
                continue
            name = os.path.relpath(path, self.home)
            fits = [r for r in RECIPES if any(n.lower() in inside for n in roms_of(r)) and
                    (not r.get('common') or os.path.basename(path).lower().startswith(r['rom']))]
            if fits and all(r['id'] not in by_id for r in fits):
                self.others.append((name, 'ROM set for %s. Now drop in the table (.vpx).' % fits[0]['title']))
            elif any(row.get('rom', '').lower() == os.path.basename(path).lower() for row in self.rows):
                self.others.append((name, 'Not a ROM set, and not needed.'))
            elif not fits:
                self.others.append((name, 'Not used by any of these tables.'))
        self.rows.sort(key=lambda r: (r['state'] == 'offered', r['title'].lower()))

    def check(self, row, used):
        recipe = row['recipe']
        if row['where'] and not self.known['wanted'].get(row['id'], recipe is not None):
            row.update(state='offered', message='In your folder, not converted.' + ('' if recipe else ' It would play with simple rules only.'))
            return
        inputs = [row['info']['stamp']]
        if recipe and recipe.get('second') == 'b2s':
            glass = max(self.glasses, default=None, key=lambda g: difflib.SequenceMatcher(None, os.path.basename(g).lower(), row['vpx'].lower()).ratio())
            stem = recipe['title'].lower().replace(' ', '')
            if glass is None or stem not in re.sub(r'[^a-z0-9]', '', os.path.basename(glass).lower()):
                row.update(state='missing', message='Needs its backglass too: the .directb2s file that comes with the table. Drop it here.')
                return
            row['second'] = glass
            inputs.append(stamp(glass))
        if recipe and roms_of(recipe):
            needed = roms_of(recipe)
            roms = row['roms'] = self.find_roms(recipe)
            missing = [n for n in needed if n not in roms]
            row['rom'] = recipe['rom'] + '.zip'
            named = next((p for p in self.sets if os.path.basename(p).lower() == row['rom'].lower()), None)
            if missing:
                message = 'Needs the ROM set %s. Drop it here.' % row['rom']
                if len(missing) < len(needed):
                    message = 'The ROM set is not complete: %s missing. Drop in the full %s.' % (', '.join(missing[:3]) + (' and more' if len(missing) > 3 else ''), row['rom'])
                elif named:
                    message = 'Your %s is not the ROM set (it has other files in it, such as colours). Drop in the real %s.' % (row['rom'], row['rom'])
                    used.add(named)
                row.update(state='missing', message=message)
                return
            for n in needed:
                used.add(roms[n][0])
            inputs += sorted({stamp(roms[n][0]) for n in needed})
        elif not recipe and row['info']['machine']:
            row['simple'] = 'Plays with simple rules: Full Tilt can not run this machine\'s own program%s yet.' % (
                ' (%s)' % row['info']['games'][0] if row['info']['games'] else '')
        elif not recipe:
            row['simple'] = 'Plays with simple rules: its own rules are not translated yet.'
        row['inputs'], row['version'] = ' / '.join(inputs), version_of(recipe)
        made = self.known['made'].get(row['id'], {})
        if (made.get('inputs'), made.get('version')) != (row['inputs'], row['version']):
            row.update(state='queued', message='Waiting: a better version can be made.' if made.get('ok') else 'Waiting to be converted.')
        elif not made.get('ok'):
            row.update(state='failed', message=made.get('message', ''))
        elif not self.installed(row['id']):
            row.update(state='queued', message='Waiting to be converted.')
        else:
            row.update(state='done', message=row.get('simple') or 'Up to date.')

    # ---- converting ----

    def convert(self, row, at, count):
        row.update(state='converting', message='This takes a minute or so.')
        before = self.known['made'].get(row['id'], {})
        usual = before.get('seconds') or 45
        start, stop = time.time(), threading.Event()

        def clock():
            while not stop.wait(0.5):
                part = (time.time() - start) / usual
                part = part * 0.9 if part < 1 else 1 - 0.1 / part
                self.progress = ((at + part) / count, 'Converting %s%s...' % (row['title'], ' (%d of %d)' % (at + 1, count) if count > 1 else ''))
                self.tell()
        watch = threading.Thread(target=clock, daemon=True)
        watch.start()
        made = {'inputs': row['inputs'], 'version': row['version'], 'ok': True}
        work = tempfile.mkdtemp(prefix='work_', dir=self.data)
        try:
            print('---- %s from %s' % (row['title'], row['vpx']))
            self.build(row, work)
        except (Exception, SystemExit) as e:
            traceback.print_exc()
            made['ok'] = False
            why = clean(e) if isinstance(e, SystemExit) else type(e).__name__
            if isinstance(e, MemoryError):
                made['message'] = 'Not enough memory to convert it. Close other programs and try again.'
            elif isinstance(e, OSError):
                made['message'] = 'Could not write or read a file: %s' % clean(e)
            elif row['recipe']:
                made['message'] = 'Could not be converted (%s). It works with %s; yours may be another version.' % (why, row['recipe']['made_for'])
            else:
                made['message'] = 'Could not be converted (%s). "More" > "Report a problem" helps to fix it.' % why
        stop.set()
        watch.join()
        if made['ok']:
            target = os.path.join(self.ready, row['id'])
            shutil.rmtree(target, ignore_errors=True)
            os.replace(work, target)
            made['seconds'] = round(time.time() - start)
            row.update(state='done', message=row.get('simple') or 'Up to date.')
        else:
            shutil.rmtree(work, ignore_errors=True)
            row.update(state='failed', message=made['message'])
        self.known['made'][row['id']] = made
        self.save()

    def build(self, row, out):
        recipe, rom = row['recipe'], None
        with tempfile.TemporaryDirectory(dir=self.data, prefix='work_') as temp:
            if recipe and roms_of(recipe):
                rom = os.path.join(temp, 'roms.zip')  # just the files needed, wherever they were
                with zipfile.ZipFile(rom, 'w') as z:
                    for name in roms_of(recipe):
                        where, member = row['roms'][name]
                        if member is None:
                            z.write(where, name)
                        else:
                            with zipfile.ZipFile(where) as full:
                                z.writestr(name, full.read(member))
            if recipe and not isinstance(recipe['build'], tuple):
                builder = __import__(recipe['build']).Builder(row['path'], rom if recipe['second'] == 'rom' else row['second'], out)
                builder.build()
            else:
                import convert
                wiring = None
                if recipe:
                    wiring = os.path.join(temp, 'wiring.txt')
                    with open(wiring, 'wb') as f:
                        f.write(source('wiring/' + recipe['build'][1]))
                builder = convert.Converter(row['path'], out, wiring)
                builder.stem = row['id']
                if rom:
                    builder.copy_roms(rom)
                builder.convert()
                builder.report()
            builder.table.ole.close()
        if not recipe:
            with open(os.path.join(out, 'table.ini'), 'w', encoding='utf-8') as f:
                f.write('[Table]\nName=%s\nGame=Visual Pinball table\nData=%s.DAT\nArgs=--table %s.DAT\nPreview=preview.bmp\n'
                        'Status=Playable - simple rules\nOrder=110\n' % (row['title'].encode('ascii', 'ignore').decode().strip() or row['id'], row['id'], row['id']))
        elif row['info'].get('id'):  # it was converted with simple rules before this converter knew it
            with open(os.path.join(out, 'replaces.txt'), 'w') as f:
                f.write(row['info'].pop('id') + '\n')

    def run(self, again=None):
        for name in os.listdir(self.data):  # left behind when the launcher was closed in the middle
            if name.startswith('work_'):
                shutil.rmtree(os.path.join(self.data, name), ignore_errors=True)
        self.take_in()
        if again:
            self.known['made'].pop(again, None)
            self.known['wanted'][again] = True
        self.look()
        self.sort_out()
        self.save()
        self.tell()
        queue = [row for row in self.rows if row['state'] == 'queued']
        for at, row in enumerate(queue):
            self.progress = (at / len(queue), 'Converting %s...' % row['title'])
            self.convert(row, at, len(queue))
            self.tell()
        self.progress = None
        self.tell()

    def forget(self, name):
        self.look()
        self.sort_out()
        for row in self.rows:
            if row['id'] == name and row.get('where'):
                self.known['wanted'][name] = False
            elif row['id'] == name and row.get('path'):
                os.remove(row['path'])
                self.known['files'].pop(row['vpx'], None)
        self.known['made'].pop(name, None)
        self.save()


def main():
    args = sys.argv[1:]
    if args == ['--check']:  # is everything there: for the builds on GitHub
        import convert, vpxfile  # noqa: E401
        for recipe in RECIPES:
            if not isinstance(recipe['build'], tuple):
                __import__(recipe['build'])
            print(recipe['id'], version_of(recipe), ' '.join(roms_of(recipe)))
        return
    if len(args) not in (1, 3) or len(args) == 3 and args[1] not in ('--again', '--forget'):
        sys.exit(__doc__)
    sys.stdout.reconfigure(encoding='utf-8', errors='replace', line_buffering=True)
    sys.stderr = sys.stdout
    if len(args) == 3 and args[1] == '--forget':
        Library(args[0]).forget(args[2])
    Library(args[0]).run(args[2] if len(args) == 3 and args[1] == '--again' else None)


if __name__ == '__main__':
    main()
