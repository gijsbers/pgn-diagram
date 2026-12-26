#!/usr/bin/env python3
"""Check WebP structure, timing and decoded pixels against static diagrams."""
import pathlib
import struct
import subprocess
import sys
import tempfile
from PIL import Image, ImageChops

animate, diagram = (pathlib.Path(p).resolve() for p in sys.argv[1:3])
count = 0


def read_chunks(data, start=12):
    assert data[:4] == b'RIFF' and data[8:12] == b'WEBP'
    assert struct.unpack_from('<I', data, 4)[0] + 8 == len(data)
    chunks = []
    pos = start
    while pos < len(data):
        tag, size = struct.unpack_from('<4sI', data, pos)
        end = pos + 8 + size
        assert end <= len(data)
        chunks.append((tag, data[pos + 8:end]))
        pos = end + (size & 1)
    assert pos == len(data)
    return chunks


def u24(data, offset):
    return int.from_bytes(data[offset:offset+3], 'little')


def metadata(path):
    chunks = read_chunks(path.read_bytes())
    anim = [payload for tag, payload in chunks if tag == b'ANIM']
    frames = [payload for tag, payload in chunks if tag == b'ANMF']
    if not frames:
        assert not anim
        return None, []
    assert len(anim) == 1
    loop = int.from_bytes(anim[0][4:6], 'little')
    # Each frame replaces its rectangle without clearing the previous one.
    assert all(f[15] == 2 for f in frames)
    assert all(b'VP8L' == f[16:20] for f in frames)
    return loop, [(2*u24(f,0), 2*u24(f,3), u24(f,6)+1,
                   u24(f,9)+1, u24(f,12)) for f in frames]


with tempfile.TemporaryDirectory() as td:
    root = pathlib.Path(td)

    def pgn(text, name='game.pgn'):
        f = root/name
        f.write_text(text, encoding='utf-8')
        return f

    def run(*args, ok=True, ext='webp', output=None):
        global count
        count += 1
        path = output or root/f'animation-{count}.{ext}'
        existed = path.exists()
        old = path.read_bytes() if existed and path.is_file() else None
        result = subprocess.run([str(animate), *map(str,args), '--size', '128',
                                 '-o', str(path)], capture_output=True, text=True)
        assert (result.returncode == 0) == ok, (args, result.stderr)
        if ok:
            assert path.is_file()
        elif old is not None:
            assert path.read_bytes() == old
        elif not existed:
            assert not path.exists()
        return path

    def decoded(path):
        with Image.open(path) as im:
            assert im.size == (128,128)
            return [im.seek(i) or im.convert('RGB') for i in range(im.n_frames)]

    def static(file, at, *options):
        dest = root/f'still-{count}-{at}.png'
        subprocess.run([str(diagram), '--pgn', str(file), '--at', at, '--size',
                        '128', *options, '--force', '-o', str(dest)], check=True)
        with Image.open(dest) as im:
            return im.convert('RGB')

    def same(a,b):
        assert ImageChops.difference(a,b).getbbox() is None

    game=pgn('[Event "Test"]\n1.e4 {ignore this} e5 (1... c5) 2.Nf3 Nc6 *')
    f=run(game, '--move-duration', '0')
    loop, frames=metadata(f)
    assert loop==0 and len(frames)==5
    assert [r[4] for r in frames]==[1000,1000,1000,1000,1000]
    assert frames[0][:4]==(0,0,128,128)
    assert any(r[2]<128 or r[3]<128 for r in frames[1:])
    for i,im in enumerate(decoded(f)):
        same(im,static(game,f'{i}p'))

    # Inclusive bounds in all three selector styles, default start/end,
    # explicit times and finite loop count.
    f=run('--pgn', game, '--from','1b','--to','2w','--move-duration','0',
          '--first-delay','250','--last-delay','750','--loop','2')
    assert metadata(f)[0]==2
    assert [r[4] for r in metadata(f)[1]]==[250,750]
    for im,at in zip(decoded(f),['2p','3p']):
        same(im,static(game,at))
    f=run(game,'--from','2w','--move-duration','0')
    assert len(decoded(f))==2
    f=run(game,'--to','1w','--move-duration','0')
    assert len(decoded(f))==2
    for at in ('0','0p','0w','0b'):
        f=run(game,'--from',at,'--to',at)
        assert len(decoded(f))==1 and metadata(f)==(None,[])
        same(decoded(f)[0],static(game,'0'))
    # Longer movement produces more frames, with the hard 11-frame cap.
    for fen,move,n in [
        ('4k3/8/8/8/8/8/4P3/4K3 w - - 0 1','e3',3),
        ('4k3/8/8/8/8/8/4P3/4K3 w - - 0 1','e4',5),
        ('7k/8/8/8/8/8/8/R3K3 w - - 0 1','Ra8+',11),
    ]:
        a=pgn(f'[SetUp "1"] [FEN "{fen}"]\n1. {move} *','distance.pgn')
        f=run(a,'--move-duration','1000','--fps','60','--loop','1')
        loop,frames=metadata(f)
        assert loop==1 and len(frames)==n+1,(move,frames)
        assert sum(r[4] for r in frames[1:-1])==1000
        ims=decoded(f)
        same(ims[0],static(a,'0'))
        same(ims[-1],static(a,'1p'))
        assert any(ImageChops.difference(ims[0],im).getbbox() for im in ims[1:-1])
    # Defaults: one second at both ends and 250 ms of movement.
    f=run(game,'--to','1p')
    frames=metadata(f)[1]
    assert frames[0][4]==frames[-1][4]==1000
    assert sum(r[4] for r in frames[1:-1])==250
    # A custom intermediate delay does not override the endpoint defaults.
    f=run(game,'--delay','375','--move-duration','0')
    assert [r[4] for r in metadata(f)[1]]==[1000,375,375,375,1000]
    # Motion times not divisible by the number of frames are preserved exactly.
    f=run(game,'--to','1p','--move-duration','301','--fps','25',
          '--delay','333','--first-delay','222','--last-delay','444')
    frames=metadata(f)[1]
    assert frames[0][4]==222 and frames[-1][4]==444
    assert sum(r[4] for r in frames[1:-1])==301
    f=run(game,'--to','1p','--move-duration','1','--fps','1')
    assert [r[4] for r in metadata(f)[1]]==[1000,1,1000]

    # Reuse the exact shared renderer at both ends of special moves.
    for fen,move in [
        ('r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1','O-O'),
        ('r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1','O-O-O'),
        ('r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1','O-O'),
        ('r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1','O-O-O'),
        ('4k3/8/8/2pP4/8/8/8/4K3 w - c6 0 22','xc6'),
        ('4k3/8/2p5/3P4/8/8/8/4K3 w - - 0 22','xc6'),
        ('4k3/8/8/8/2Pp4/8/8/4K3 b - c3 0 22','xc3'),
        ('7k/P7/8/8/8/8/8/7K w - - 0 5','a8=Q+'),
        ('1r5k/P7/8/8/8/8/8/7K w - - 0 5','axb8=N'),
        ('7k/8/8/8/8/8/p7/7K b - - 0 5','a1=R+'),
    ]:
        a=pgn(f'[SetUp "1"] [FEN "{fen}"]\n{move} *','special.pgn')
        for flip in ([],['--flip']):
            opts=['--mark','squares','--turn','--grayscale',
                  '--dark','steelblue','--light','#f4e8cf','--border','navy',*flip]
            f=run(a,*opts)
            ims=decoded(f)
            assert 2<len(ims)<=12
            same(ims[0],static(a,'0',*opts))
            same(ims[-1],static(a,'1p',*opts))
            for im in ims:
                r,g,b=im.split()
                same(r,g)
                same(g,b)
            # Movement really changes image content in between.
            assert any(ImageChops.difference(ims[0],im).getbbox() for im in ims[1:-1])

    # Markers and colors, LAN, numbered game selection, and FEN move numbers.
    a=pgn('1. e4 *\n[Event "LAN"]\n1. e2-e4 e7-e5 2. Ng1-f3 *','multiple.pgn')
    f=run(a,'--game','2','--from','1w','--to','2w','--move-duration','0')
    assert len(decoded(f))==3
    a=pgn('[SetUp "1"] [FEN "4k3/8/8/8/8/8/8/4K3 b - - 0 22"]\n22... Kf7 23. Kf2 *','black.pgn')
    f=run(a,'--from','22b','--to','23w','--mark','arrow','--turn')
    for im,at in ((decoded(f)[0],'22b'),(decoded(f)[-1],'23w')):
        same(im,static(a,at,'--mark','arrow','--turn'))
    for opts in [('--from','22w'),('--from','3p'),('--to','3p'),('--from','2p','--to','1p')]:
        run(a,*opts,ok=False)
    bad=pgn('1. e4 Zz9 *','invalid.pgn')
    run(bad,ok=False)
    run(bad,'--to','1p')
    run(pgn('1. e4 -- *','null.pgn'),ok=False)
    for opts in [('--unknown',),('--to','0x'),('--from','99999999999p'),
                 ('--from',''),('--game','2'),('--loop','65536'),
                 ('--delay','0'),('--first-delay','0'),('--last-delay','0'),
                 ('--fps','0'),('--fps','61'),('--move-duration','-1'),
                 ('--move-duration','60001'),('--mark','bad'),('--dark','badcolor'),
                 ('--light',''),('--border','badcolor'),('--eval',)]:
        run(game,*opts,ok=False)
    run(game,ext='png',ok=False)
    run('--pgn',game,game,ok=False)
    # Output protection, including a hard link to input with .webp extension.
    output=root/'protected.webp'
    output.write_bytes(b'keep')
    run(game,output=output,ok=False)
    run(game,'--force','--to','0',output=output)
    original=game.read_bytes()
    alias=root/'alias.webp'
    alias.hardlink_to(game)
    run(game,'--force',output=alias,ok=False)
    assert game.read_bytes()==original
    for arg in ('--help','-h','-?','--version','--palette'):
        count+=1
        r=subprocess.run([str(animate),arg],capture_output=True,text=True,check=True)
        assert r.stdout and not r.stderr
        if arg=='--palette':
            assert r.stdout==subprocess.check_output([str(diagram),arg],text=True)
        else:
            assert 'pgn-animate 0.2.0' in r.stdout
print(f'PASS: {count} animation CLI/image cases and exact decoded-frame comparisons')
