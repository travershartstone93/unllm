"""Evaluation-only. Materialize a cohort before baseline or candidate runs."""
import json
from pathlib import Path
import random
import sys

here = Path(__file__).resolve().parent.parent
old, dest = map(Path, sys.argv[1:3])
load = lambda path: json.loads(path.read_text())
rng = random.Random(78239)
rows = []
fixtures = load(here/'fixtures.json')

def role(ops, fmt):
    return [{'format': fmt, 'from': 'input', 'operations': ops}]

def push(identifier, group, text, mime, roles, samples=None, **extra):
    rows.append(dict(id=identifier, group=group, request=text, input=mime, roles=roles,
                     samples=samples or [], **extra))

for c in load(here/'cases.json'):
    name = c['id']
    kind = {'directory':'directory','database':'database','keys':'keys'}.get(name,'text')
    f = fixtures[c.get('variant', 'dir' if kind=='directory' else kind)]
    samples = [[kind, f['dev'], c['dev']], *[[kind,x,y] for x,y in zip(f['held'],c['held'])]] if c['roles'] else []
    push(name,'known-short',c['request'],c['input'],c['roles'],samples,
         status=c.get('status','ok'),equivalents=c.get('equivalents',[]))

def historical(identifier, group, task, text=None):
    folder = old/'history'/task
    spec = load(folder/'saved-spec.json')
    roles = []
    for item in spec.get('roles',[]):
        req = item['requirement']
        ops = [[o['outcome'],o.get('parameters',{})] for o in req.get('operations',[req]) if 'outcome' in o]
        roles.append({'format':item['output_type'],'from':'input','operations':ops})
    push(identifier,group,text or (folder/'request.txt').read_text().strip(),spec.get('input_type'),roles,history=task)

for h in sorted((old/'history').iterdir()):
    if h.is_dir(): historical('history-'+h.name,'known-history',h.name)
path_set = load(here/'milestones/path-order.json')
for c in path_set['cases'] + load(here/'milestones/path-order-prerequisites.json')['cases']:
    key = c.get('expected_case',c['id'])
    ops = next(k['operations'] for k in path_set['cases'] if k['id']==key)
    push(c['id'],'known-order',c['request'],'text/plain',role([[k,{}] for k in ops],'text/plain'),
         [['text',f['input'],[f['expected'][key]]] for f in path_set['fixtures']])

historical('para-state','reserved-phrasing','sensors',
    'Our greenhouse produces a headerless TSV, one sensor identifier and one integer temperature per row. '
    'A sensor reaching at least 30 starts a warning. Suppress further warnings for that sensor until its '
    'temperature is at most 25. Save the one-based row positions where warnings start as a JSON array '
    'in observation order. Take source and destination paths and reject a missing source.')
historical('para-uri','reserved-phrasing','create',
    'My bookmarks are in a text/uri-list file. I want a JSON array of the addresses, last bookmark first, '
    'keeping duplicates. Take the input and output filenames as arguments.')
push('para-reorder','reserved-phrasing','Read a text file. Alphabetize its lines. Keep only the first two from the ordered result. Save one per line.',
     'text/plain',role([['sort_lines',{}],['first_items',{'count':2}]],'text/plain'),
     [['text',s,[sorted(s)[:2]]] for s in [fixtures['text']['dev'],*fixtures['text']['held']]])

ops = {
    'basenames': ('Extract the filename component from every path',lambda x:[i.rsplit('/',1)[-1] for i in x]),
    'filename_stems': ('Strip the directory and the last extension from each path',lambda x:[Path(i).stem for i in x]),
    'unique_lines': ('Remove duplicate entries, retaining the first occurrence',lambda x:list(dict.fromkeys(x))),
    'reverse_order': ('Reverse the order of those entries',lambda x:x[::-1]),
    'last_items': ('Keep the last three items',lambda x:x[-3:]),
    'first_items': ('Take the first two items',lambda x:x[:2]),
    'object_keys': ('List its object keys in alphabetical order',sorted),
    'database_views': ('List the names of the database views in ascending order',sorted),
    'byte_lengths': ('Calculate the UTF-8 byte length of every remaining string',lambda x:[len(i.encode()) for i in x]),
    'item_count': ('Count the remaining entries',lambda x:[len(x)]),
    'matching_lines': ('Keep only strings containing the literal "a"',lambda x:[i for i in x if 'a' in i]),
    'prefixed_lines': ('Keep only strings beginning with "a"',lambda x:[i for i in x if i.startswith('a')]),
}
params = {'last_items':{'count':3},'first_items':{'count':2},'matching_lines':{'needle':'a'},'prefixed_lines':{'prefix':'a'}}
families = [
    ('path-map', 'text', 'text/plain', 'A text file lists one path per line.', [['basenames','filename_stems'],['first_items','last_items']]),
    ('object-project','keys','application/json','Start with a JSON object.',[['object_keys'],['reverse_order','last_items'],['byte_lengths']]),
    ('database-filter','database','application/vnd.sqlite3','The source is a SQLite database.',[['database_views'],['matching_lines','prefixed_lines']]),
    ('filter-reduce','text','text/plain','The source is a plain text file with one entry per line.',[['matching_lines','prefixed_lines'],['unique_lines'],['item_count','byte_lengths']]),
]
inputs = {'text':[['a.txt','b.md'],['a/z.md','a/z.md','z/a.csv','aa','ba','a/x'],['é.md','abcd','a','a'],[]],
          'keys':[['foo'],['ab','zebra','a','éé'],['later','é','another'],[]],
          'database':[['a'],['bar','atom','bee','aa'],['z','map','b'],[]]}
for family,kind,mime,intro,slots in families:
    chain=[rng.choice(slot) for slot in slots]
    fmt='application/json' if chain[-1] in ('byte_lengths','item_count') else 'text/plain'
    text=intro+' '+'. '.join(ops[k][0] for k in chain)+'. '+('Write a JSON array.' if fmt=='application/json' else 'Write one result per line to a text file.')
    samples=[]
    for source in inputs[kind]:
        value=source
        for k in chain: value=ops[k][1](value)
        samples.append([kind,source,[value]])
    push(family,'reserved-composition',text,mime,role([[k,params.get(k,{})] for k in chain],fmt),samples)
push('missing-limit','reserved-ambiguity','Read a text file. Keep the last few lines in their original order. Save them as plain text.',
     'text/plain',[],status='clarify',missing=['count','many','number'])
push('missing-literal','reserved-ambiguity','From a text file, keep the lines starting with a particular prefix. Write a text file.',
     'text/plain',[],status='clarify',missing=['prefix','string','text'])
dest.write_text(json.dumps(rows,indent=2,ensure_ascii=False)+'\n')
