"""Validate the native gas lab exports, then embed their float32 fields for offline review."""
import argparse
import base64
import csv
import gzip
import json
import math
from pathlib import Path
import numpy as np

SCENES = ('straight','turned','side','sphere')
CASES = ('base','wind','warm','slip','fine')
FIELDS = ('mass','mx','my','mz','energy')
C = math.sqrt(1.4*101325/1.225)
def check(test, message):
    if not test:
        raise ValueError(message)

def read_log(path):
    groups = {k:[] for k in CASES}
    with path.open(encoding='utf-8',newline='') as f:
        for src in csv.DictReader(f):
            tag=src.pop('case')
            r={key:float(val) for key,val in src.items()}
            check(tag in groups and all(math.isfinite(val) for val in r.values()),'invalid row')
            series=groups[tag]
            idx=len(series)
            m=2 if tag=='fine' else 1
            check((r['frame'],r['nx'],r['ny'],r['nz'],r['dx'])==(idx,m*56,m*20,m*40,.375/m),'grid')
            check((r['wind'],r['mu'],r['k'],r['wall_k'])==(
                12 if tag=='wind' else 0, 0 if tag=='slip' else 1.81e-5,
                0 if tag=='slip' else .026, 330 if tag=='warm' else 0),'conditions')
            check(abs(r['t']-idx*.001)<1e-12 and 0<=r['cfl']<=.6,'sample clock')
            if idx:
                check(r['steps']>series[-1]['steps'] and r['cpu_ms']>=series[-1]['cpu_ms'],'clock order')
                check(0<r['dt']<=.001 and r['cfl']>0,'invalid step')
            else:
                check(r['steps']==0 and r['dt']==0,'initial value')
            first=series[0] if idx else r
            for key,transfer,atol in zip(FIELDS,(0,r['ix'],r['iy'],r['iz'],r['joules']),(1e-7,1e-6,1e-6,1e-6,1e-3)):
                err=r[key]-first[key]-r['in_'+key]+transfer
                check(abs(err)<atol and abs(err-r['err_'+key])<atol*.01,'budget '+key)
            if tag!='warm':
                check(r['joules']==0 and r['watts']==0,'adiabatic')
            if tag=='slip':
                check(all(r['v'+a]==0 for a in 'xyz'),'viscous force')
            series.append(r)
    check(all(len(v)==11 for v in groups.values()),'sample count')
    check(all(r['solid']==groups['base'][0]['solid']*8 for r in groups['fine']),'refined wall count')
    return groups

def validate(path,row,expected):
    shape=tuple(int(row['n'+a]) for a in 'zyx')+(5,)
    check(path.stat().st_size==math.prod(shape)*4,'binary size')
    a=np.fromfile(path,dtype='<f4').reshape(shape)
    check(np.isfinite(a).all(),'nonfinite field')
    mask=a[:,:,:,0]==0
    check(int(mask.sum())==row['solid'] and np.all(a[mask]==0),'solid count')
    if expected is not None:
        check(np.array_equal(mask,expected),'geometry changed')
    rho,u,v,w,p=a[~mask].astype(np.float64).T
    check((rho>0).all() and (p>0).all(),'nonphysical gas')
    scale=row['dx']**3
    for key,q in zip(FIELDS,(rho,rho*u,rho*v,rho*w,2.5*p+.5*rho*(u*u+v*v+w*w))):
        # Binary is float32; budgets above use the solver's double precision.
        check(abs(q.sum()*scale-row[key])<=3e-7*np.abs(q).sum()*scale+1e-6,'raw '+key)
    return mask,a

def encode(field):
    # Transpose component and byte lanes before gzip. No rounding or spatial filtering.
    lanes=field.reshape(-1,5).view('u1').T.copy()
    return base64.b64encode(gzip.compress(lanes.tobytes(),compresslevel=4,mtime=0)).decode('ascii')

def build(src,output,table=None):
    result={}
    rows=[]
    masks=[]
    for scene in SCENES:
        folder=src/scene
        logs=read_log(folder/'history.csv')
        fields={}
        low=None
        speed=C*(2 if scene=='sphere' else .1)
        for tag,series in logs.items():
            expected=low
            if tag=='fine':
                expected=low.repeat(2,axis=0).repeat(2,axis=1).repeat(2,axis=2)
            fields[tag]=[]
            for idx,r in enumerate(series):
                ax,az=r['air_x'],r['air_z']
                primary,secondary=(az,ax) if scene=='side' else (ax,az)
                check(abs(primary-speed)<1e-8 and secondary==r['wind'],'freestream vector')
                m=math.hypot(ax,az)
                fx,fz=r['px']+r['vx'],r['pz']+r['vz']
                r['drag_N']=(ax*fx+az*fz)/m
                r['side_N']=(ax*fz-az*fx)/m
                r['lift_N']=r['py']+r['vy']
                r['along_Ns']=(ax*r['ix']+az*r['iz'])/m
                rows.append({'scene':scene,'case':tag,**r})
                if tag=='fine' and idx!=10:
                    fields[tag].append(None)
                    continue
                expected,a=validate(folder/f'{tag}-{idx}.bin',r,expected)
                if idx==0:
                    gas=a[~expected]
                    check(np.all(gas==np.array([1.225,ax,0,az,101325],dtype='<f4')),'initial velocity')
                if low is None:
                    low=expected
                    masks.append(low)
                    if scene!='sphere':
                        check(low[:,0,:].any() and not low[20,0,28] and low[20,1,28],'clearance')
                fields[tag].append(encode(a))
        b=logs['base'][-1]
        f=logs['fine'][-1]
        check(b['drag_N']>0 and f['drag_N']>0 and logs['warm'][-1]['joules']!=0,'unresponsive simulation')
        check(logs['wind'][-1]['side_N']!=b['side_N'],'cross wind')
        print(f"{scene} 10 ms axial N {b['drag_N']:.4f} / {f['drag_N']:.4f} "
              f"delta {(f['drag_N']/b['drag_N']-1)*100:.2f}% "
              f"impulse Ns {b['along_Ns']:.4f} / {f['along_Ns']:.4f} "
              f"heat J {logs['warm'][-1]['joules']:.6f}  wind side N {logs['wind'][-1]['side_N']:.4f}")
        result[scene]=dict(speed=speed,logs=logs,fields=fields)
    check(not np.array_equal(masks[0],masks[1]),'duplicate orientation')
    check(np.array_equal(masks[0],masks[2]),'side changed solid')
    page=Path(__file__).with_suffix('.html').read_text(encoding='utf-8')
    check(page.count('__NATIVE__')==1,'template')
    page=page.replace('__NATIVE__',json.dumps(result,separators=(',',':'),allow_nan=False))
    output.write_bytes(page.encode('utf-8'))
    if table:
        with table.open('w',newline='',encoding='utf-8') as f:
            writer=csv.DictWriter(f,fieldnames=list(rows[0]))
            writer.writeheader()
            writer.writerows(rows)
    for k in FIELDS:
        print('max absolute dt-ledger residual',k,max(abs(r['err_'+k]) for r in rows))
    print('PASS 220 samples, 180 complete volume fields, 20 runs',output.stat().st_size,'bytes')

if __name__=='__main__':
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('root',type=Path)
    cli.add_argument('output',type=Path)
    cli.add_argument('--csv',type=Path)
    opts=cli.parse_args()
    build(opts.root,opts.output,opts.csv)
