"""Regression tests for exported Gas Lab data. No engine or third-party imports."""
import struct,sys
from pathlib import Path
from GasReview import load,verify


def checks(root):
    key='fast'
    rows,blob=load(root,key)

    def reject(name,log=rows,data=blob):
        try:verify(key,log,data)
        except ValueError as e:print('PASS rejected',name,str(e))
        else:raise AssertionError('accepted '+name)
    reject('missing frame',rows[1:])
    reject('partial grid',data=blob[:-4])
    for name,bad in [('time',.001),('force_x',1e26),('mass',99),('cfl',1.1),('energy_error',1e28),
                     ('impulse_x',float('nan')),('in_mass',15.),('span',-1)]:
        log=[r.copy() for r in rows]
        log[2][name]=bad
        reject(name,log)
    for name,sample in [('negative pressure',(1.,0.,0.,-1.)),('mask drift',(0.,0.,0.,0.)),
                        ('invalid speed',(1.,float('nan'),0.,101325.))]:
        raw=bytearray(blob)
        struct.pack_into('<4f',raw,128*64*16,*sample)
        reject(name,data=raw)
    for k in ('fastHi','sodHi','planHi','sideHi'):
        _,a=load(root,k)
        _,b=load(root,k[:-2])
        for x in range(128):
            for y in range(64):
                v=b[16*(128*y+x):16*(128*y+x+1)]
                for j in (2*y,2*y+1):
                    p=16*(256*j+2*x)
                    if a[p:p+32]!=v+v:raise ValueError('initial grid mismatch '+k)
        print('PASS common initial field',k)
    if load(root,'plan')[1][:131072]==load(root,'side')[1][:131072]:
        raise ValueError('same vehicle pose')
    print('PASS vehicle orientation changes mask')


if __name__=='__main__':checks(Path(sys.argv[1]))
