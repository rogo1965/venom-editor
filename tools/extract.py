import re, sys, json
def strarrays(src):
    arrs={}
    for m in re.finditer(r'static\s+final\s+String\[\]\s+(\w+)\s*=\s*(?:new\s+String\[\]\s*)?\{(.*?)\};', src, re.S):
        arrs[m.group(1)] = re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(2))
    return arrs
def keyregex(expr):
    # expr like "osc" + osc + "waveform"   or "glidetime"
    parts = re.split(r'\s*\+\s*', expr.strip())
    rx=''
    for p in parts:
        p=p.strip()
        if p.startswith('"'): rx+=re.escape(p.strip('"'))
        else: rx+=r'\d+'
    return '^'+rx+'$'
def extract(path, extra_arrays=None):
    src=open(path).read()
    arrs=strarrays(src)
    if extra_arrays: 
        for k,v in extra_arrays.items(): arrs.setdefault(k,v)
    defs=[]
    params=None
    stmts=re.split(r';', src)
    for s in stmts:
        s2=' '.join(s.split())
        m=re.search(r'params\s*=\s*(\w+)\s*$', s2)
        if m and m.group(1) in arrs: params=arrs[m.group(1)]; continue
        m=re.search(r'params\s*=\s*new\s+String\[\]\s*\{(.*)\}\s*$', s2)
        if m: params=re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(1)); continue
        m=re.search(r'new Chooser\("([^"]*)",\s*this,\s*(.*?),\s*(params|\w+)\s*\)', s2)
        if m:
            p = params if m.group(3)=='params' else arrs.get(m.group(3))
            defs.append(dict(kind='choice',label=m.group(1),rx=keyregex(m.group(2)),choices=p)); continue
        m=re.search(r'new CheckBox\("([^"]*)",\s*this,\s*(.*?)(,\s*(true|false))?\s*\)', s2)
        if m:
            defs.append(dict(kind='bool',label=m.group(1),rx=keyregex(m.group(2)),flip=m.group(4)=='true')); continue
        m=re.search(r'new LabelledDial\("([^"]*)",\s*this,\s*(.*?),\s*\w+,\s*(-?\d+),\s*(-?\d+)(?:,\s*(-?\d+))?\s*\)', s2)
        if m:
            d=dict(kind='int',label=m.group(1),rx=keyregex(m.group(2)),min=int(m.group(3)),max=int(m.group(4)),off=int(m.group(5)) if m.group(5) else None)
            ma=re.search(r'addAdditionalLabel\("([^"]*)"\)', s2)
            defs.append(d); continue
        m=re.search(r'addAdditionalLabel\("([^"]*)"\)', s2)
        if m and defs and 'extra' not in defs[-1]: defs[-1]['extra']=m.group(1)
    return defs, arrs
if __name__=='__main__':
    d,a=extract(sys.argv[1])
    print(len(d)); 
    for x in d[:200]: print(x['kind'],x['rx'],x['label'],x.get('extra',''),x.get('min',''),x.get('max',''),len(x.get('choices') or []))
