"""Publish a verified engine build from an explicitly configured local workstation."""
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import subprocess
import sys
import tempfile
import time
import xml.etree.ElementTree as ET
import zipfile

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'out'
BUILD = OUT / 'build/win64'
SETTINGS = OUT / 'GitHubRelease.json'
SNAP = OUT / 'PublishSnapshot.json'
MANIFEST = 'Tools/PublishFiles.txt'


def require(ok, description):
    if not ok:
        raise SystemExit(description)


def run(*args, cwd=ROOT):
    result = subprocess.run(args, cwd=cwd, stdout=subprocess.PIPE, check=True)
    return result.stdout.decode('utf8', errors='replace').strip()


def sha(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def write_json(path, data):
    temp = path.with_suffix('.new')
    temp.write_text(json.dumps(data, indent=2) + '\n', encoding='utf8')
    os.replace(temp, path)


def inventory():
    files = {}
    lines = (ROOT / MANIFEST).read_text('utf8').splitlines()
    for line in lines + ['-  ' + MANIFEST]:
        check, rel = line.split('  ', 1)
        path = ROOT / rel
        require(re.fullmatch(r'[\w./-]+', rel) and '..' not in rel and
                path.resolve().is_relative_to(ROOT) and
                path.resolve().relative_to(ROOT).as_posix() == rel and
                rel not in files, f'Invalid path {rel}')
        parts = PurePosixPath(rel).parts
        if len(parts) == 1:
            require(rel in ('LICENSE', 'NOTICE.md', 'README.md', 'README.en.md', '.gitignore',
                            'CMakePresets.json', 'CMakeLists.txt'), rel)
        else:
            require(parts[0] in ('Engine', 'Apps', 'cmake', 'Tools', 'Docs', 'Tests', 'Content'), rel)
        digest = sha(path)
        if check == '-':
            text = path.read_text(encoding='utf8')
            require(not re.search(r'(?i)(?:[a-z]:[/\\]Users[/\\]|gh[pousr]_[a-z0-9]{30,}|'
                                  r'github_pat_[a-z0-9_]{32,}|-----BEGIN [A-Z ]*PRIVATE KEY-----|\x00)',
                                  text), f'Review source before publishing {rel}')
        else:
            require(digest == check, f'Changed data {rel}')
        files[rel] = digest
    for top in ('Engine', 'Apps', 'Tools', 'cmake', 'Tests'):
        for path in (ROOT / top).rglob('*'):
            if path.is_file() and path.suffix.lower() in ('.cpp', '.hpp', '.inl', '.def', '.hlsl',
                                                         '.hlsli', '.cmake', '.py', '.ps1', '.in', '.txt'):
                rel = path.relative_to(ROOT).as_posix()
                require(rel in files, 'Add or review new source file ' + rel)
    return files


def number(tag):
    return tuple(map(int, tag.removeprefix('v').split('.')))


def pack(folder, tag, files):
    src = folder / 'source'
    install = folder / 'install'
    for rel, digest in files.items():
        path = src / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT / rel, path)
        require(sha(path) == digest, f'Changed during packaging {rel}')
    run('cmake', '--install', str(BUILD), '--config', 'Release', '--prefix', str(install))
    require((install / 'LICENSE').is_file() and (install / 'NOTICE.md').is_file() and
            any((install / 'bin').glob('*.exe')), 'Incomplete install')
    artifacts = []
    for base, name in ((src, 'source'), (install, 'windows-x64')):
        archive = folder / f'MAJOTO-{tag}-{name}.zip'
        with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED, compresslevel=7) as z:
            for f in sorted(base.rglob('*')):
                if not f.is_file():
                    continue
                rel = f.relative_to(base).as_posix()
                if base == install:
                    require((files.get(rel) == sha(f) or
                             (f.suffix.lower() in {'.exe', '.dxil', '.gpk', '.modules', '.bin', '.bits',
                                                    '.mjt', '.low', '.tsv', '.def'} and
                              (f.suffix.lower() in {'.exe', '.dxil', '.gpk', '.modules'} or
                               sha(f) in files.values()))) and f.resolve().is_relative_to(install),
                            'Check installation file ' + rel)
                z.write(f, f'MAJOTO-{tag}/' + rel)
        with zipfile.ZipFile(archive) as z:
            require(z.testzip() is None, f'Archive verification failed {name}')
        artifacts.append(archive)
    sums = folder / 'SHA256SUMS.txt'
    sums.write_text(''.join(f'{sha(f)}  {f.name}\n' for f in artifacts), encoding='ascii', newline='\n')
    return {f.name: sha(f) for f in artifacts + [sums]}


def publish(cfg, tag, files, saved_tests):
    gh = cfg['cli']
    repo = cfg['repository']
    account = cfg['account']
    require(repo == account + '/MAJOTO' and re.fullmatch('[a-zA-Z0-9-]+', account), 'Check public repo')
    os.environ.update(GH_HOST='github.com', GH_PROMPT_DISABLED='1', GIT_TERMINAL_PROMPT='0')
    os.environ['PATH'] = str(Path(gh).parent) + os.pathsep + os.environ['PATH']

    def api(path):
        return json.loads(run(gh, 'api', path))

    def releases():
        data = run(gh, 'api', '--paginate', '--slurp', f'repos/{repo}/releases?per_page=100')
        return {r['tag_name']: r for page in json.loads(data) for r in page}

    def await_release(ready):
        # GitHub's paged list can lag a successful draft, upload or edit request.
        for delay in (0, 2, 3, 5, 8, 13, 21):
            time.sleep(delay)
            current = releases().get(tag)
            if current and ready(current):
                return current
        raise SystemExit('Remote release is not ready. Re-run the verified build to resume.')

    def release(*args):
        return run(gh, 'release', *args, '--repo', repo)

    meta = api('repos/' + repo)
    require(api('user')['login'] == account and meta['full_name'] == repo and
            meta['visibility'] == 'public' and meta['default_branch'] == 'main' and
            meta['permissions']['push'], 'Check GitHub identity, repo and permission')
    published = releases()
    if tag in published and not published[tag]['draft']:
        # Recover a completed release if the process exited before persisting its local receipt.
        previous = OUT / 'releases' / tag / 'state.json'
        if previous.is_file():
            receipt = json.loads(previous.read_text('utf8'))
            if (receipt.get('parent') == cfg.get('head') and receipt.get('commit') and
                    receipt['commit'] == api(f'repos/{repo}/git/ref/tags/{tag}')['object']['sha'] and
                    receipt['commit'] == api(f'repos/{repo}/branches/main')['commit']['sha'] and
                    {a['name']: a.get('digest') for a in published[tag]['assets']} ==
                    {k: 'sha256:' + v for k, v in receipt['digests'].items()}):
                cfg.update(head=receipt['commit'], files=sorted(receipt['files']))
                write_json(SETTINGS, cfg)
        print('Already published. Skipping', published[tag]['html_url'])
        return
    require(all(number(t) < number(tag) for t in published if t != tag and
                re.fullmatch(r'v\d+\.\d+\.\d+', t)), 'Version must increase')
    head = api(f'repos/{repo}/branches/main')['commit']['sha']
    directory = OUT / 'releases' / tag
    state = directory / 'state.json'
    if not state.exists():
        require(head == cfg['head'] and tag not in published, 'Review unexpected remote changes')
        directory.parent.mkdir(exist_ok=True, parents=True)
        temp = Path(tempfile.mkdtemp(dir=directory.parent))
        digests = pack(temp, tag, files)
        write_json(temp / 'state.json', dict(files=files, digests=digests, parent=head))
        temp.rename(directory)
    saved = json.loads(state.read_text('utf8'))
    require(saved['files'] == files and head in (saved['parent'], saved.get('commit')), 'Review pending version')
    for name, digest in saved['digests'].items():
        require(sha(directory / name) == digest, 'Pending archive changed')
    remote = 'https://github.com/' + repo + '.git'
    checkout = directory / 'checkout'

    def git(*args, cwd=checkout):
        return run('git', '-c', 'credential.helper=', '-c', 'credential.helper=!gh auth git-credential',
                   '-c', 'core.autocrlf=false', '-c', 'core.quotepath=false', '-c', 'core.hooksPath=NUL', *args, cwd=cwd)

    if not saved.get('commit'):
        if not (checkout / '.git').is_dir():
            git('clone', '--branch', 'main', '--single-branch', remote, str(checkout), cwd=directory)
        require(git('rev-parse', 'HEAD') == head, 'Remote advanced while building')
        for name in git('ls-files').splitlines():
            if name not in files:
                require(name in cfg.get('files', []), 'Unrecognized remote file ' + name)
                git('rm', '--', name)
        shutil.copytree(directory / 'source', checkout, dirs_exist_ok=True)
        git('add', '--', '.')
        require(set(git('ls-files').splitlines()) == set(files), 'Git file list differs from manifest')
        for rel, digest in files.items():
            require(sha(checkout / rel) == digest, 'Staged source differs ' + rel)
        user = f"{api('user')['id']}+{account}@users.noreply.github.com"
        git('-c', 'user.name=' + account, '-c', 'user.email=' + user, 'commit', '-m', 'MAJOTO ' + tag)
        saved['commit'] = git('rev-parse', 'HEAD')
        write_json(state, saved)
    commit = saved['commit']
    require(git('remote', 'get-url', 'origin') == remote and git('rev-parse', 'HEAD') == commit, 'Check Git checkout')
    if not git('tag', '-l', tag):
        git('tag', tag, commit)
    require(git('rev-parse', tag) == commit, 'Unexpected tag')
    if head != commit:
        # Send a sized request through proxies that reject large chunked Git uploads.
        git('-c', 'http.version=HTTP/1.1', '-c', 'http.postBuffer=134217728', 'push', '--atomic', 'origin', 'HEAD:refs/heads/main', 'refs/tags/' + tag)
    require(api(f'repos/{repo}/git/ref/tags/{tag}')['object']['sha'] == commit and
            api(f'repos/{repo}/branches/main')['commit']['sha'] == commit, 'Check tag or branch')
    if tag not in published:
        notes = directory / 'notes.md'
        notes.write_text(f"MAJOTO {tag} · C++20 / Direct3D 12\n\n"
                         f"Windows x64 便携包与完整引擎源码，已通过 {saved_tests} 项测试。"
                         "解压后从 bin 目录启动。下载后可使用 SHA256SUMS.txt 核对文件。\n\n"
                         "引擎代码采用 MIT 许可证，数据来源见 NOTICE.md。游戏和外部素材单独管理。\n",
                         encoding='utf8')
        release('create', tag, '--draft', '--verify-tag', '--title', 'MAJOTO ' + tag[1:], '--notes-file', str(notes))
    draft = await_release(lambda entry: entry['draft'])
    existing = {a['name'] for a in draft['assets']}
    for name in saved['digests']:
        if name not in existing:
            release('upload', tag, str(directory / name))

    def verified(entry):
        return {a['name']: a.get('digest') for a in entry['assets'] if a['state'] == 'uploaded'} == {
            name: 'sha256:' + d for name, d in saved['digests'].items()}

    await_release(lambda entry: entry['draft'] and verified(entry))
    release('edit', tag, '--draft=false', '--latest')
    final = await_release(lambda entry: not entry['draft'] and verified(entry))
    cfg.update(head=commit, files=sorted(files))
    write_json(SETTINGS, cfg)
    print(final['html_url'])


if __name__ == '__main__':
    cfg = json.loads(SETTINGS.read_text('utf-8-sig'))
    require(cfg.get('enabled') is True, 'Local release publishing is disabled')
    files = inventory()
    version = re.search(r'project\(MAJOTO\s+VERSION\s+(\d+\.\d+\.\d+)\s', (ROOT / 'CMakeLists.txt').read_text('utf8'))
    require(version, 'Expected a MAJOTO semantic version')
    tag = 'v' + version[1]
    if sys.argv[1:] == ['snapshot']:
        write_json(SNAP, dict(files=files, start=time.time()))
        print(tag, len(files), 'verified input files')
    elif sys.argv[1:] == ['publish']:
        snap = json.loads(SNAP.read_text('utf8'))
        report = BUILD / 'results-release.xml'
        require(files == snap['files'] and report.stat().st_mtime >= snap['start'], 'Stale build or test result')
        results = ET.parse(report).getroot()
        saved_tests = int(results.get('tests', 0))
        require(saved_tests > 0 and len(results.findall('testcase')) == saved_tests and
                all(results.get(key) == '0' for key in ['failures', 'skipped', 'disabled']) and
                all(results.find('.//' + node) is None for node in ['failure', 'error', 'skipped']), 'Tests incomplete')
        publish(cfg, tag, files, saved_tests)
    else:
        raise SystemExit('Use Tools/Verify.ps1')
