import re,sys
sys.path.insert(0,'/home/claude/gen')
from extract import extract
def javalist(src,name):
    m=re.search(r'String\[\]\s+'+name+r'\s*=\s*new\s+String\[\]\s*\{(.*?)\};',src,re.S)
    return re.findall(r'"([^"]*)"',m.group(1))
def run(java,listname):
    src=open(java).read()
    names=javalist(src,listname)
    defs,arrs=extract(java)
    out=[]
    for i,n in enumerate(names):
        d=next((x for x in defs if re.match(x['rx'],n)),None)
        out.append((i,n,d))
    return out,arrs,src
if __name__=='__main__':
    out,_,_=run(sys.argv[1],sys.argv[2])
    for i,n,d in out:
        if d is None: print(i,n)
