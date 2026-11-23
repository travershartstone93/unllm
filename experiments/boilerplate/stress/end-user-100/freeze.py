"""Freeze the user-visible inputs and oracle outputs before the first hosted call."""
import hashlib
import json
from pathlib import Path
from fixtures import HERE, expected, load_tasks, records

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def main():
    tasks=load_tasks()
    manifest=[]; text=['# 100 end-user requests','', 'Each entry contains the exact English sent to the production runner.','']
    for t in tasks:
        gold={f:expected(t,records(t['domain'],f)) for f in ('ordinary','boundary','empty','transfer','sparse')}
        assert any(any(out) for out in gold.values()) and all(not x for x in gold['empty'])
        manifest.append(dict(id=t['id'],family=t['family'],prompt=t['prompt'],expected=gold))
        text+=['## '+t['id']+' · '+t['family'],'',t['prompt'],'']
    (HERE/'REQUESTS.md').write_text('\n'.join(text))
    (HERE/'gold.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+'\n')
    names=['tasks.txt','fixtures.py','check.py','REQUESTS.md','gold.json']
    (HERE/'freeze.sha256').write_text(''.join(f'{digest(HERE/n)}  {n}\n' for n in names))
if __name__=='__main__': main()
