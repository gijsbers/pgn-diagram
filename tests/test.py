#!/usr/bin/env python3
"""CLI and image format tests; only Python's standard library required."""
import pathlib, subprocess, sys, tempfile, struct, re, xml.etree.ElementTree as ET
exe = pathlib.Path(sys.argv[1]).resolve()
START = 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1'
E4 = 'rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1'
E4E5 = 'rnbqkbnr/pppp1ppp/8/4p3/4P3/8/PPPP1PPP/RNBQKBNR w KQkq e6 0 2'
N_F3 = 'rnbqkbnr/pppp1ppp/8/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R b KQkq - 1 2'
NS = {'s':'http://www.w3.org/2000/svg'}
count=0
with tempfile.TemporaryDirectory() as td:
    tmp=pathlib.Path(td)
    def pgn(text,name='game.pgn'):
        f=tmp/name; f.write_text(text,encoding='utf-8'); return f
    def run(*args,ok=True,ext='svg',size=128,extra=()):
        global count
        count+=1
        f=tmp/('img'+str(count)+'.'+ext)
        c=subprocess.run([str(exe),*map(str,args),'--size',str(size),'--print-fen','-o',str(f),*map(str,extra)],capture_output=True,text=True)
        assert (c.returncode==0)==ok,(args,c.returncode,c.stderr)
        assert f.exists()==ok,(args,f.exists())
        if ok and ext=='svg':
            root=ET.parse(f).getroot(); assert root.attrib['width']==str(size)
            assert root.find('s:desc',NS).text.startswith('FEN: '+c.stdout.strip())
        return c.stdout.strip(),f,c.stderr
    f=pgn('\ufeff[Event "SAN"] {header comment} [Result "*"]\n1.e4 {1-0 [Event "not a game"]} e5 (1... c5 (1... e6)) 2.Nf3 $1 Nc6 *\n[Event "LAN"] [Result "*"]\n1. e2-e4 e7e5 2. Ng1-f3 Nb8c6 *')
    for i in [1,2]:
        for selector,expected in [('0',START),('0p',START),('0w',START),('0b',START),('1p',E4),('1w',E4),('2p',E4E5),('1b',E4E5),('3p',N_F3),('2w',N_F3)]:
            assert run('--pgn',f,'--game',i,'--at',selector)[0]==expected
    assert run('--pgn',f,'--game',2,'--at','2w','--mark','arrow')[0]==N_F3
    for pos in ['0x','-1p','1x','4w','999999999999p']:
        run('--pgn',f,'--at',pos,ok=False)
    run('--pgn',f,'--game',3,ok=False)
    # Tagless games, including same-line boundaries and trailing comments.
    raw=pgn('1. e4 * {after result} 1. d4 *','tagless.pgn')
    assert run('--pgn',raw,'--game',2,'--at','1p')[0].split()[0].endswith('RNBQKBNR')
    assert run('--pgn',raw,'--game',2,'--at','1p')[0].split()[0]=='rnbqkbnr/pppppppp/8/8/3P4/8/PPP1PPPP/RNBQKBNR'
    # Nonstandard start: black's move 22 is the first relative ply.
    black=pgn('[SetUp "1"] [FEN "4k3/8/8/8/8/8/8/4K3 b - - 0 22"]\n22... Kf7 23. Kf2 *','black.pgn')
    assert run('--pgn',black,'--at','22b')[0]==run('--pgn',black,'--at','1p')[0]=='8/5k2/8/8/8/8/8/4K3 w - - 1 23'
    assert run('--pgn',black,'--at','23w')[0]==run('--pgn',black,'--at','2p')[0]
    run('--pgn',black,'--at','22w',ok=False)
    # Omitted pawn file: normal capture, en passant, and ambiguity rejection.
    for name,fen,move,expected in [
        ('ep','4k3/8/8/2pP4/8/8/8/4K3 w - c6 0 22','xc6','4k3/8/2P5/8/8/8/8/4K3 b - - 0 22'),
        ('capture','4k3/8/2p5/3P4/8/8/8/4K3 w - - 0 22','xc6','4k3/8/2P5/8/8/8/8/4K3 b - - 0 22'),
        ('promotion','7k/P7/8/8/8/8/8/7K w - - 0 5','Pa7-a8=Q+','Q6k/8/8/8/8/8/8/7K b - - 0 5'),
        ('castle','r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1','O-O','r3k2r/8/8/8/8/8/8/R4RK1 b kq - 1 1')]:
        a=pgn(f'[SetUp "1"] [FEN "{fen}"]\n{move} *',name+'.pgn')
        assert run('--pgn',a,'--at','1p','--mark','squares')[0]==expected
    for fen in ['4k3/8/2p5/1P1P4/8/8/8/4K3 w - - 0 22','4k3/8/2p5/8/1N6/8/8/4K3 w - - 0 22']:
        a=pgn(f'[SetUp "1"] [FEN "{fen}"]\n22. xc6 *','reject.pgn')
        run('--pgn',a,'--at','1p',ok=False)
    invalid=pgn('1. e4 Zz9 *','invalid.pgn')
    assert run('--pgn',invalid,'--at','1p')[0]==E4
    run('--pgn',invalid,'--at','2p',ok=False)
    null=pgn('1. e4 -- *','null.pgn'); run('--pgn',null,'--at','2p',ok=False)
    # FEN and output format; truly grayscale PNG (IHDR colour type 0).
    for gray in [False,True]:
        for mark in ['none','line','arrow','squares']:
            args=['--fen',E4,'--mark',mark,'--last-move','e2e4']+(['--grayscale'] if gray else ['--color'])
            result,path,_=run(*args,ext='png',size=256)
            b=path.read_bytes(); assert b[:8]==b'\x89PNG\r\n\x1a\n'; assert struct.unpack('>II',b[16:24])==(256,256); assert b[25]==(0 if gray else 2)
            result,path,_=run(*args)
            if gray:
                for el in ET.parse(path).getroot().findall('s:polygon',NS):
                    c=el.attrib['fill'][1:]; assert c[:2]==c[2:4]==c[4:]
            assert result==E4
    _,p1,_=run('--pgn',f,'--at','0','--mark','none'); _,p2,_=run('--pgn',f,'--at','0','--mark','arrow'); assert p1.read_bytes()==p2.read_bytes()
    _,p1,_=run('--fen',E4,'--mark','arrow','--last-move','e2e4'); _,p2,_=run('--fen',E4,'--mark','arrow','--last-move','e2e4','--flip'); assert p1.read_bytes()!=p2.read_bytes()
    run('--fen',E4,'--mark','arrow',ok=False)
    run('--fen',E4,'--last-move','z2e4',ok=False)
    run('--fen','bad fen',ok=False)
    run('--fen',E4,'--at','2p',ok=False)
    run('--pgn',f,'--fen',E4,ok=False)
    # All help aliases and version are standalone commands.
    for arg in ['--help','-h','-?','--version']:
        count+=1
        c=subprocess.run([str(exe),arg],capture_output=True,text=True)
        assert c.returncode==0 and 'pgn-diagram 0.5.1' in c.stdout
        if arg!='--version': assert '--dark' in c.stdout and '--version' in c.stdout and '--palette' in c.stdout and '--turn' in c.stdout
    # Trailing FEN fields default to w - - 0 1, but supplied fields are strict.
    fen='4k3/8/2P5/8/8/8/8/4K3 b - - 12 22'
    fields=fen.split(); defaults=['','w','-','-','0','1']
    for n in range(1,7):
        expected=' '.join(fields[:n]+defaults[n:]); assert run('--fen',' '.join(fields[:n]))[0]==expected
    zero_fen=zero_pgn=None
    for pos in ['0','0p','0w','0b']:
        f0,a,_=run('--fen',fen,'--at',pos); p0,b,_=run('--pgn',black,'--at',pos)
        assert f0==fen and p0=='4k3/8/8/8/8/8/8/4K3 b - - 0 22'
        if zero_fen is None: zero_fen=a.read_bytes(); zero_pgn=b.read_bytes()
        assert a.read_bytes()==zero_fen and b.read_bytes()==zero_pgn
    for invalid in ['',fen+' extra',fields[0]+' x',fields[0]+' w X',fields[0]+' w - - -1']:
        run('--fen',invalid,ok=False)
    # Inspect board fills, contrast text, grayscale and option-order independence.
    def fills(path): return [x.attrib['fill'] for x in ET.parse(path).getroot().findall('s:polygon',NS)]
    for bg,ink in [('black','#ffffff'),('white','#000000'),('#777','#000000'),('#234','#ffffff')]:
        _,path,_=run('--fen',E4,'--light','#abc','--dark','SteelBlue','--border',bg)
        colours=fills(path); assert colours[1]==ink and '#aabbcc' in colours and '#4682b4' in colours
        assert colours[66]==ink  # first coordinate stroke follows 64 squares
    for c in ['#12','#xyz','unknown-colour','', 'transparent']:
        run('--fen',E4,'--border',c,ok=False)
    args=['--fen',E4,'--light','gold','--dark','#1357ab','--border','navy','--mark','squares','--last-move','e2e4']
    _,a,_=run(*args,'--grayscale'); _,b,_=run('--grayscale',*args); assert a.read_bytes()==b.read_bytes()
    for c in fills(a): assert c[1:3]==c[3:5]==c[5:7]
    _,p,_=run(*args,'--grayscale',ext='png',size=256); assert p.read_bytes()[25]==0
    _,p,_=run('--fen',E4,'--border','black','--no-coordinates'); assert len(fills(p))<len(fills(run('--fen',E4,'--border','black')[1]))
    # Palette output is generated from the same table used by the parser.
    count+=1
    c=subprocess.run([str(exe),'--palette'],capture_output=True,text=True)
    assert c.returncode==0 and not c.stderr
    palette=[tuple(line.split()) for line in c.stdout.splitlines()]
    table=pathlib.Path(__file__).resolve().parents[1]/'src/colours.inc'
    expected=[(name,'#'+rgb.upper()) for name,rgb in re.findall(r'\{"([a-z]+)",0x([0-9A-Fa-f]{6})\}',table.read_text())]
    assert palette==expected and len(palette)==148
    assert len(set(name for name,_ in palette))==len(palette)
    assert dict(palette)['steelblue']=='#4682B4' and dict(palette)['navy']=='#000080'
    for name,rgb in palette:
        _,path,_=run('--fen',E4,'--light',name,'--dark',name,'--border',name)
        assert fills(path)[0]==rgb.lower() and fills(path)[2]==rgb.lower() and fills(path)[3]==rgb.lower(),name
    # Side-to-move: check the actual circle geometry, palette and metadata.
    # The last polygon is the solid disk.
    def check_turn(args, white, flip=False, mono=False, coords=True, mark=False):
        common=list(args)+['--light','#f4e8cf','--dark','steelblue','--border','navy']
        if flip: common+=['--flip']
        if mono: common+=['--grayscale']
        if not coords: common+=['--no-coordinates']
        if mark: common+=['--mark','arrow']
        fen,base,_=run(*common)
        fen2,path,_=run(*common,'--turn')
        assert fen==fen2 and (fen.split()[1]=='w')==white
        root=ET.parse(path).getroot(); shapes=root.findall('s:polygon',NS)
        expected='White to move' if white else 'Black to move'
        assert root.find('s:desc',NS).text.endswith('; '+expected)
        assert expected not in ET.parse(base).getroot().find('s:desc',NS).text
        if coords: assert len(shapes)==len(ET.parse(base).getroot().findall('s:polygon',NS))+1
        shape=shapes[-1]
        points=[tuple(map(float,p.split(','))) for p in shape.attrib['points'].split()]
        assert len(points)==48
        cx=sum(x for x,y in points)/len(points); cy=sum(y for x,y in points)/len(points)
        radius=42*.30
        expected_y=800-42-radius-3 if white!=flip else 42+radius+3
        assert abs(cx-779)<.01 and abs(cy-expected_y)<.01
        assert min(y for x,y in points)>=42 and max(y for x,y in points)<=758
        assert min(x for x,y in points)>760
        assert abs(max(x for x,y in points)-cx-radius)<.02
        # Match the actual effective colours of a1/a2 squares (unchanged by arrow).
        square_colours={shape.attrib['fill'] for shape in shapes[2:66]}
        assert shapes[-1].attrib['fill'] in square_colours
        assert shapes[-1].attrib['fill']==shapes[2+(1 if white else 0)].attrib['fill']
        if mono:
            for shape in shapes:
                c=shape.attrib['fill']; assert c[1:3]==c[3:5]==c[5:7]
        else: assert shapes[-1].attrib['fill']==('#f4e8cf' if white else '#4682b4')
        return path
    for white,fen in [(True,START),(False,E4)]:
        for flip in (False,True):
            for mono in (False,True):
                for coords in (False,True):
                    check_turn(['--fen',fen],white,flip,mono,coords)
        # PNG uses the same scene; verify actual format and changed bytes.
        for mono in (False,True):
            args=['--fen',fen]+(['--grayscale'] if mono else [])
            _,a,_=run(*args,ext='png',size=256)
            _,b,_=run(*args,'--turn',ext='png',size=256)
            assert a.read_bytes()!=b.read_bytes() and b.read_bytes()[25]==(0 if mono else 2)
    for selector,white in [('0',True),('1w',False),('1b',True),('2w',False)]:
        check_turn(['--pgn',f,'--at',selector],white,mark=True)
    for selector,white in [('0b',False),('22b',True),('23w',False)]:
        check_turn(['--pgn',black,'--at',selector],white,mark=True)
    check_turn(['--fen',START.split()[0]],True)
    # The former option name is no longer accepted.
    _,_,error=run('--fen',START,'--side-to-move',ok=False)
    assert 'unknown option: --side-to-move' in error
    # Border identical to disk: contrasting outline must remain visible.
    for bg in ('white','black','#777'):
        _,path,_=run('--fen',START,'--light',bg,'--border',bg,'--turn')
        colours=fills(path); assert colours[-1]==colours[0] and colours[-2]!=colours[0]
    # No overwrite unless authorised; never overwrite source even with --force.
    result=tmp/'existing.svg'; result.write_text('keep')
    c=subprocess.run([str(exe),'--fen',E4,'-o',str(result)],capture_output=True); assert c.returncode and result.read_text()=='keep'
    original=tmp/'source.svg'; original.write_text('1. e4 *'); c=subprocess.run([str(exe),'--pgn',str(original),'--force','-o',str(original)],capture_output=True); assert c.returncode and original.read_text()=='1. e4 *'
print(f'PASS: {count} CLI/image cases plus output protection checks')
