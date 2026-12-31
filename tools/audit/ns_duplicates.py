#!/usr/bin/env python3
"""Audit (read-only): which duplicate type names from docs/audit/data/duplicates.csv are
defined in the SAME namespace (real ODR risk) rather than in different namespaces.
Usage: python3 tools/audit/inventory.py && python3 tools/audit/ns_duplicates.py"""
import csv,re,sys
def strip(src):
    src=re.sub(r'//[^\n]*','',src); src=re.sub(r'/\*.*?\*/','',src,flags=re.S)
    src=re.sub(r'"(\\.|[^"\\\n])*"','""',src); src=re.sub(r"'(\\.|[^'\\\n])*'","''",src)
    return src
def defs(path,name):
    s=strip(open(path,errors='replace').read()); out=[]
    stack=[]; i=0; pending=None
    tok=re.compile(r'namespace\s+([\w:]*)\s*\{|\{|\}|\b(struct|class|enum\s+class|enum|using)\s+'+re.escape(name)+r'\b\s*([^;{]*)([;{=])')
    for m in tok.finditer(s):
        t=m.group(0)
        if t.startswith('namespace'):
            stack.append(('ns',m.group(1) or '(anon)'))
        elif t=='{': stack.append(('b',None))
        elif t=='}':
            if stack: stack.pop()
        else:
            if m.group(4)=='{' or m.group(4)=='=' :
                scope=[x[1] for x in stack if x[0]=='ns']
                nested=any(x[0]=='b' for x in stack)
                out.append(('::'.join(scope)+('::<nested>' if nested else ''),m.group(2)))
            if m.group(4)=='{': stack.append(('b',None))
    return out
rows=list(csv.reader(open('docs/audit/data/duplicates.csv')))[1:]
real=0
for r in rows:
    name=r[0]; files=r[2].split()
    d=[(f,x) for f in files for x in defs(f,name)]
    tops=[(f,ns) for f,(ns,k) in d if '<nested>' not in ns]
    byns={}
    for f,ns in tops: byns.setdefault(ns,set()).add(f)
    clash={ns:fs for ns,fs in byns.items() if len(fs)>1}
    if clash: real+=1; print('CLASH',name,clash)
print('real same-namespace duplicates:',real,'of',len(rows))
