import re, sys
sys.path.insert(0,'/home/claude/gen')
from match import run
D='/home/claude/ext/edisyn/edisyn/synth/maudiovenom/'
choiceArrays={}  # tuple->name
def carr(lst):
    t=tuple(lst)
    if t not in choiceArrays: choiceArrays[t]='kC%d'%len(choiceArrays)
    return choiceArrays[t]
def lab(d): return (d['label']+(' '+d['extra'] if d.get('extra') else '')).strip()
rows={'S':[],'M':[],'G':[]}
def add(model,key,label,tab,sec,kind,enc='Plain',raw=-1,raw2=-1,bit=-1,inv=0,mn=0,mx=127,off=0,choices=None):
    if kind=='Choice': mn,mx=0,len(choices)-1
    if kind=='Bool': mn,mx=0,1
    rows[model].append(dict(key=key,label=label,tab=tab,sec=sec,kind=kind,enc=enc,raw=raw,raw2=raw2,bit=bit,inv=inv,mn=mn,mx=mx,off=off,ch=carr(choices) if choices else None,nch=len(choices) if choices else 0))
def num(k):
    m=re.search(r'\d+',k); return m.group(0) if m else ''
# ---------------- SINGLE
out,arrs,src=run(D+'MAudioVenom.java','parameters')
def stab(k):
    if re.match(r'osc\dvolume|ringmod|extin',k): return ('Osc','Mixer')
    if k=='waveshape' or k.startswith('waveshape'): return ('Osc','Osc 1')
    if k=='fmlevel': return ('Osc','Osc 3')
    if re.match(r'osc\d',k): return ('Osc','Osc '+num(k))
    if k.startswith('filter') or k in('cutoff','resonance','boost'): return ('Filter','Filter')
    if re.match(r'env\d',k): return ('Env','Env '+num(k)+(' (Amp)' if num(k)=='1' else ' (Filter)' if num(k)=='2' else ''))
    if re.match(r'lfo\d',k): return ('LFO','LFO '+num(k))
    if k.startswith('tremolo'): return ('LFO','Tremolo')
    if re.match(r'mod\d',k): return ('Mod Matrix','Slot '+num(k))
    if k.startswith('channel'): return ('FX','Channel')
    for p,n in [('hiloeq','Insert: Hi/Lo EQ'),('bandpass','Insert: EQ Bandpass'),('compressor','Insert: Compressor'),('autowah','Insert: Auto Wah'),('distortion','Insert: Distortion'),('reducer','Insert: Reducer')]:
        if k.startswith(p): return ('FX',n)
    if k.startswith('aux1'): return ('FX','Aux 1 Reverb/Delay')
    if k.startswith('aux2'): return ('FX','Aux 2 Chorus/Delay')
    if k.startswith('mastereq'): return ('FX','Master EQ')
    if k.startswith('arp'): return ('Arp','Arpeggiator')
    return ('Voice','Voice')
BOOL127={'glidemode','unisonmode','aux1mode','aux2mode','arpbipolar','arplatchkeys','arpenable'}
for i,n,d in out:
    if n=='-' : continue
    tab,sec=stab(n)
    if n=='oscflags':
        for b,k,l,inv in [(0,'waveshape','Waveshape',0),(1,'osc2sync','Sync to Osc 1',0),(2,'osc3sync','Sync to Osc 1',0),(3,'osc1keytrack','Keytrack',1),(4,'osc2keytrack','Keytrack',1),(5,'osc3keytrack','Keytrack',1)]:
            t,s=stab(k); add('S',k,l,t,s,'Bool','Bit',raw=i,bit=b,inv=inv)
        continue
    if n=='cutoffhigh':
        add('S','cutoff','Cutoff','Filter','Filter','Int','Cutoff14',raw=106,raw2=107,mn=0,mx=16383); continue
    if n=='cutofflow': continue
    m=re.match(r'mod(\d+)(source|destination|scaling)',n)
    if m:
        s=int(m.group(1))
        if m.group(2)=='source': add('S',n,'Source',tab,sec,'Choice',raw=i,choices=arrs['MOD_SOURCES'])
        elif m.group(2)=='destination': add('S',n,'Destination',tab,sec,'Choice','ModDest',raw=i,choices=arrs['EXTENDED_MOD_DESTINATIONS' if s>2 else 'MOD_DESTINATIONS'])
        else: add('S',n,'Amount',tab,sec,'Int',raw=i,off=64)
        continue
    if d is None: print('skip',n); continue
    L=lab(d)
    if d['kind']=='choice': add('S',n,L,tab,sec,'Choice',raw=i,choices=d['choices'])
    elif d['kind']=='bool': add('S',n,L,tab,sec,'Bool','Bool127' if n in BOOL127 else 'Plain',raw=i)
    else: add('S',n,L,tab,sec,'Int','ArpOct' if n=='arpoctaverange' else 'Plain',raw=i,mn=d['min'],mx=d['max'],off=d['off'] or 0)
# ---------------- MULTI
out,arrs,src=run(D+'MAudioVenomMulti.java','parameters')
MB127=re.compile(r'part\denable|part\dunisonmode|aux[12]mode|part\darp(enable|bipolar|latchkeys)')
def mtab(k):
    m=re.match(r'part(\d)arp',k)
    if m: return ('Multi Arp','Part %s Arp'%m.group(1))
    m=re.match(r'part(\d)',k)
    if m: return ('Multi Parts','Part '+m.group(1))
    if k.startswith('aux1'): return ('Multi FX','Aux 1 Reverb/Delay')
    if k.startswith('aux2'): return ('Multi FX','Aux 2 Chorus/Delay')
    return ('Multi FX','Master')
seen=set()
for i,n,d in out:
    if n=='-': continue
    if n in seen: n='aux1gatedelaytime'
    seen.add(n)
    tab,sec=mtab(n)
    m=re.match(r'part(\d)source',n)
    if m:
        p=m.group(1)
        add('M','part%schannelsingle'%p,'Channel From',tab,'Part '+p,'Choice','Bit',raw=i,bit=0,choices=arrs['VOICE_SOURCES'])
        add('M','part%svoicesingle'%p,'Voice From',tab,'Part '+p,'Choice','Bit',raw=i,bit=1,choices=arrs['VOICE_SOURCES'])
        continue
    m=re.match(r'part(\d)controlenable',n)
    if m:
        p=m.group(1)
        for b,k,l in [(0,'pitchbendenable','Rx Pitch Bend'),(1,'modwheelenable','Rx Mod Wheel'),(2,'sustainenable','Rx Sustain'),(3,'expressionenable','Rx Expression'),(4,'keyboardenable','Venom Keys'),(5,'externalmidiinputenable','Ext MIDI In')]:
            add('M','part'+p+k,l,tab,sec,'Bool','Bit',raw=i,bit=b)
        continue
    m=re.match(r'part(\d)arpsource',n)
    if m:
        add('M',n,'Source',tab,sec,'Choice','MultiArpSrc',raw=i,raw2=int(m.group(1))-1,choices=arrs['ARP_SOURCES']); continue
    if n=='aux1gatedelaytime':
        add('M',n,'Gate/Delay Time',tab,sec,'Int',raw=i); continue
    if d is None: print('mskip',n); continue
    L=lab(d)
    if d['kind']=='choice': add('M',n,L,tab,sec,'Choice',raw=i,choices=d['choices'])
    elif d['kind']=='bool': add('M',n,L,tab,sec,'Bool','Bool127' if MB127.match(n) else 'Plain',raw=i)
    else: add('M',n,L,tab,sec,'Int',raw=i,mn=d['min'],mx=d['max'],off=d['off'] or 0)
# ---------------- GLOBAL
out,arrs,src=run(D+'MAudioVenomGlobal.java','parameters')
GB127={'midisingleselect','midimultiselect','usbrecord','monorecord','localmode'}
for i,n,d in out:
    if n=='mastertempomsb': add('G','mastertempo','Master Tempo','Global','Global','Int','Tempo16',raw=3,raw2=4,mn=50,mx=300); continue
    if n=='mastertempolsb': continue
    L=lab(d)
    if n=='arpeggiatorroute': add('G',n,L,'Global','Global','Choice','Bool127',raw=i,choices=d['choices']); continue
    if d['kind']=='choice': add('G',n,L,'Global','Global','Choice',raw=i,choices=d['choices'])
    elif d['kind']=='bool': add('G',n,L,'Global','Global','Bool','Bool127' if n in GB127 else 'Plain',raw=i)
    else: add('G',n,L,'Global','Global','Int',raw=i,mn=d['min'],mx=d['max'],off=d['off'] or 0)
# ---------------- emit
def cs(s): return '"'+s.replace('\\','\\\\').replace('"','\\"')+'"'
o=['// GENERATED by gen.py from Edisyn (Apache-2.0, Sean Luke) M-Audio Venom editors. Do not edit by hand.','#pragma once','#include "VenomTypes.h"','namespace venom {']
for t,nm in choiceArrays.items():
    o.append('static const char* const %s[] = { %s };'%(nm,', '.join(cs(x) for x in t)))
for m,arr in [('S','kSingleDefs'),('M','kMultiDefs'),('G','kGlobalDefs')]:
    o.append('static const Def %s[] = {'%arr)
    for r in rows[m]:
        o.append('    { %s, %s, %s, %s, Kind::%s, Enc::%s, %d, %d, %d, %d, %d, %d, %d, %s, %d },'%(cs(r['key']),cs(r['label']),cs(r['tab']),cs(r['sec']),r['kind'],r['enc'],r['raw'],r['raw2'],r['bit'],r['inv'],r['mn'],r['mx'],r['off'],r['ch'] or 'nullptr',r['nch']))
    o.append('};')
    o.append('static constexpr int %sCount = (int) (sizeof (%s) / sizeof (%s[0]));'%(arr,arr,arr))
o.append('}')
open(sys.argv[1],'w').write('\n'.join(o)+'\n')
print({k:len(v) for k,v in rows.items()})
