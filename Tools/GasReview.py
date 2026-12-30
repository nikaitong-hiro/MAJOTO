"""Build the offline MAJOTO Gas Lab viewer from native finite-volume snapshots."""
import base64,csv,gzip,json,math,struct,sys
from pathlib import Path

CASES=[
  ('fastHi','圆柱 · Ma 2.00','fast'),('fast','圆柱 · Ma 2.00','fastHi'),
  ('slow','圆柱 · Ma 0.45',''),('transonic','圆柱 · Ma 0.85',''),('sonic','圆柱 · Ma 1.15',''),
  ('square','方柱 · Ma 2.00',''),('sodHi','激波管','sod'),('sod','激波管','sodHi'),
  ('planHi','车体投影 · 0°','plan'),('plan','车体投影 · 0°','planHi'),
  ('sideHi','车体投影 · 90°','side'),('side','车体投影 · 90°','sideHi')]


def load(root,key):
    folder=root/('pose36' if key.startswith('plan') else 'pose45' if key.startswith('side') else 'record')
    tag=key.replace('side','plan')
    with (folder/'samples.csv').open(encoding='utf8',newline='') as inp:
        rows=[{k:float(v) for k,v in row.items() if k!='case'} for row in csv.DictReader(inp) if row['case']==tag]
    blob=(folder/f'gas_{tag}.bin').read_bytes()
    return rows,blob


def verify(key,rows,blob):
    fine=key.endswith('Hi')
    w=256 if fine else 128
    h=w//2
    dx=48./w
    tube=key.startswith('sod')
    duration=.2*48/math.sqrt(100000) if tube else .03
    if len(rows)!=31 or len(blob)!=31*w*h*16:raise ValueError('incomplete '+key)
    state=struct.Struct('<4f')
    rho0,u0,_,p0=state.unpack_from(blob)
    first=None
    mask=None
    for n,r in enumerate(rows):
        if (not all(map(math.isfinite,r.values())) or r['frame']!=n or r['width']!=w or r['height']!=h or
            r['dx']!=dx or abs(r['time']-duration*n/30)>1e-13 or
            (n and (r['steps']<=rows[n-1]['steps'] or not 0<r['cfl']<=.60001))):
            raise ValueError('bad clock '+key)
        mass=xmom=ymom=energy=0.
        walls=set()
        at=n*w*h*16
        for i,(rho,u,v,p) in enumerate(state.iter_unpack(memoryview(blob)[at:at+w*h*16])):
            if rho==0 and p==0 and u==0 and v==0:
                walls.add(i)
                continue
            if not(rho>0 and p>0 and math.isfinite(rho+u+v+p)):raise ValueError('nonphysical sample')
            mass+=rho
            xmom+=rho*u
            ymom+=rho*v
            energy+=2.5*p+.5*rho*(u*u+v*v)
        if mask is None:mask=walls
        if walls!=mask or tube!=bool(not walls):raise ValueError('mask')
        span=len({i//w for i in walls})*dx
        if span!=r['span']:raise ValueError('span')
        if span and abs(r['cd']-r['force_x']/(.5*rho0*u0*u0*span))>1.e-5*max(1.,abs(r['cd'])):
            raise ValueError('pressure force')
        total=[z*dx*dx for z in (mass,xmom,ymom,energy)]
        m,e=r['mass'],r['energy']
        if not first:first=total
        if abs(total[0]-m)>1e-6*m or abs(total[3]-e)>1e-6*e:raise ValueError('inconsistent state')
        flux=[r['in_mass'],r['in_x']-r['impulse_x'],r['in_y']-r['impulse_y'],r['in_energy']]
        for i,(scale,name) in enumerate(zip((m,math.sqrt(m*e),math.sqrt(m*e),e),('mass','x','y','energy'))):
            if abs(total[i]-first[i]-flux[i])>1e-6*scale or abs(r[name+'_error'])>1e-9*scale:
                raise ValueError('budget '+name)
    print('PASS',key,'frames 31, final force',round(r['force_x'],3),'N/m, max CFL',round(max(s['cfl'] for s in rows),5))


def build(root,path):
    entries={}
    for key,name,match in CASES:
        rows,blob=load(root,key)
        verify(key,rows,blob)
        pack=base64.b64encode(gzip.compress(blob,compresslevel=4,mtime=0)).decode()
        entries[key]=dict(name=name,pair=match,log=rows,frames=pack)
    template=Path(__file__).with_name('GasReview.html').read_text('utf8')
    with path.open('x',encoding='utf8',newline='\n') as f:
        f.write(template.replace('__GAS_RUNS__',json.dumps(entries,separators=(',',':'),ensure_ascii=False,allow_nan=False)))
    print('PASS',len(entries),'runs,',sum(len(v['log']) for v in entries.values()),'native snapshots')


if __name__=='__main__':
    build(Path(sys.argv[1]),Path(sys.argv[2]))
