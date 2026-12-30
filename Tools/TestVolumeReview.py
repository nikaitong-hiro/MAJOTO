"""Check that damaged input cannot be presented as a successful volume experiment."""
import csv, sys, tempfile
from pathlib import Path
import numpy as np
import VolumeReview as review

root=Path(sys.argv[1])/'straight'
rows=list(csv.DictReader((root/'history.csv').read_text().splitlines()))
series=review.read_log(root/'history.csv')
def expect(reason,action):
    try:
        action()
    except ValueError as error:
        assert reason in str(error), (reason,str(error))
        print('rejected',reason)
        return
    raise RuntimeError(reason)

with tempfile.TemporaryDirectory(dir=Path(sys.argv[1])) as tmp:
    p=Path(tmp)/'bad.csv'
    for k,n,reason in [('cfl','1','sample clock'),('frame','7','grid'),('mx','0','budget'),
                       ('in_energy','400000','budget'),('px','nan','invalid row'),('wind','-4','conditions')]:
        with p.open('w',newline='') as f:
            w=csv.DictWriter(f,fieldnames=rows[0].keys())
            w.writeheader()
            w.writerows([rows[0],{**rows[1],k:n}]+rows[2:])
        expect(reason,lambda:review.read_log(p))
    row=series['base'][10]
    mask,good=review.validate(root/'base-10.bin',row,None)
    def raw(reason,a):
        a.tofile(p)
        expect(reason,lambda:review.validate(p,row,mask))
    raw('binary size',good[1:])
    for reason,col,val in [('raw mass',0,100),('nonfinite',1,np.nan),('nonphysical',4,-1)]:
        bad=good.copy()
        bad[0,0,0,col]=val
        raw(reason,bad)
    raw('geometry changed',np.roll(good,1,axis=2))
print('PASS 11 corruptions rejected')
