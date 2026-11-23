"""Independent fixture and expected-output generator. No production imports."""
import csv
import io
import json
import re
import sqlite3
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path, PurePosixPath
from urllib.parse import urlsplit

# Columns absent from the input are calculated only in the evaluator.
DOMAINS = [
    ("stock.tsv", "sku aisle qty", "The input is headerless TSV: SKU, aisle, integer on-hand quantity. Reading numbers start at one."),
    ("ledger.csv", "side ref cents", "The input is a CSV with the header side,ref,cents. Side is book or bank; cents is a signed integer. Data row numbers start at one, excluding the header."),
    ("scans.db", "parcel depot state minute", "The input is a SQLite database with a scans table: seq (integer scan ID), parcel, depot, state, minute (integer). Scan order is ascending seq."),
    ("readings.json", "sensor room minute temp", "The input is a JSON array of readings with sensor and room strings and integer minute and temp. Use array order for reading order."),
    ("feed.xml", "editor section state title", "The input XML is a feed containing article elements in document order. Each article has editor, section and state attributes and one title child. The states draft and live mean draft and published."),
    ("backup.zip", "path base parent top depth ext size payload", "The input is a ZIP of regular files and directory entries. Member paths are relative and use forward slashes. Use exact case unless instructed otherwise."),
    ("project", "path base parent top depth ext size payload", "The input is a directory of regular files and subdirectories. Use forward slashes in relative paths. Include hidden entries unless explicitly excluded."),
    ("saved.uri", "uri scheme host bare", "The input is a text/uri-list file. Skip empty lines and lines beginning with #, accept LF or CRLF, and retain the original URI spelling. HTTP(S) authorities in this export are plain hostnames."),
    ("build.tsv", "prereq target", "The input is a headerless TSV. Each line gives a prerequisite and then its dependent module. Line numbers start at one."),
    ("bookings.json", "id room start stop state", "The input is a JSON array of bookings with unique string id, string room, integer start and stop minutes, and state equal to active or canceled. Each stop is later than its start."),
]
FORMATS = {"JSON": "a JSON array of strings", "text": "headerless text, one result row per line with a tab between fields"}
HERE = Path(__file__).resolve().parent

def load_tasks():
    tasks = []
    domain = -1
    for line in (HERE / "tasks.txt").read_text().splitlines():
        if line.startswith("# "):
            domain += 1
            family = line[2:]
            continue
        request, *queries = line.split(" @@ ")
        formats = ["JSON" if q.startswith("JSON ") else "text" for q in queries]
        queries = [q.removeprefix("JSON ") for q in queries]
        arg = "input path followed by one output file path" if len(queries)==1 else "input path followed by the first and second output file paths in the stated order"
        output = FORMATS[formats[0]] if len(queries)==1 else "both files as " + FORMATS["text"]
        prompt = f"{request}\n\n{DOMAINS[domain][2]} Make a reusable C++ command-line program taking the {arg}. Write {output}. For no results, write an empty array or empty text file as appropriate."
        tasks.append(dict(id=f"H{len(tasks)+1:03}", domain=domain, family=family, prompt=prompt, queries=queries, formats=formats))
    assert domain==9 and len(tasks)==100 and all(len(t["queries"]) in (1,2) for t in tasks)
    return tasks

# Compact inline fixtures use | only as field separator. Native input encoders
# below generate real CSV quoting, XML entities, ZIP bytes and SQLite pages.
DATA = [
"""B|W|6;A|E|2;C|E|0;B|W|2;A|E|1;B|W|2;C|S|4;A|N|5;A|N|5;B|E|0;A|N|2;D|S|1;E|S|0;F|W|7""",
"""book|R1|5;book|R1|5;bank|R1|5;bank|R1|5;bank|R2|-20;book|R2|-15;bank|R,3|10;book|R4|-5;bank|R5|4;book|R5|2;book|R5|2;bank|R6|-20;bank|R5|4;book|R1|-5;book|R5|4""",
"""P2|East|pickup|0;P1|North|pickup|5;P1|South|out|20;P2|East|out|25;P1|South|delivered|40;P1|South|delivered|45;P3|West|out|60;P2|North|delivered|70;P1|East|out|75;P4|West|pickup|85;P3|West|out|90""",
"""S2|A|1|4;S1|A|1|8;S1|A|2|9;S3|C|2|-2;S1|A|3|7;S2|A|12|8;S1|B|14|4;S2|A|12|5;S1|B|24|8;S3|C|1441|0;S4|C|1441|-1;S2|B|1442|8""",
"""Amy|News|draft|Fish & Chips;Bo|News|live|Fish & Chips;Amy|News|live|Fish & Chips;Cal|Arts|draft|Morning;Bo|Arts|live|Café;Di|Brief|draft|Short;Eve|News|live|Today;Amy|Arts|live|Café;Bo|News|draft|Café;Cal|Arts|live|A < B""",
"""src/main.cpp|hello;test/main.cpp|;notes/Readme.TXT|hello;notes/README|memo;data/A.csv|a,b;data/sub/a.CSV|a,b;cache/empty|;root.txt|memo;.env|;src/lib.hpp|xyz;build/test.cpp|hidden;.git/.stamp|;deep/x/y/z.txt|abcdef;notes/readme.txt|hello;empty|""",
None,
"""https://EXAMPLE.com/a#one;file:///tmp/x;https://EXAMPLE.com/a#one;https://EXAMPLE.com/a#two;http://other.org/k;file:///tmp/x;HTTPS://Example.Com/b;ftp://srv/x;http://example.com/x;https://z.net/f#x;https://z.net/f#x;https://EXAMPLE.com/a#one""",
"""core|parse;parse|app;core|app;io|app;code|io;parse|app;x|y;y|x;x|x;core|io;core|parse;solo|tip;tip|app""",
"""B|West|40|60|active;A|West|50|80|active;C|West|60|75|active;D|West|60|75|active;F|East|60|70|canceled;G|East|10|70|canceled;H|Hall|10|20|active;I|Hall|20|30|active;J|Hall|5|60|canceled;K|West|90|110|active"""
]
DATA[6] = DATA[5]
EXTRA = [
"q|Cold|0;q|Cold|5;q|Cold|1;r|Cold|0;r|Cold|0;s|Up|9;s|Up|2;q|Up|7",
'bank|E,7|-7;book|E,7|-7;bank|E,7|-7;book|Z|6;bank|Z|3;bank|Z|3;book|T|0;bank|ZZ|-6',
'X|T|delivered|1;Y|V|pickup|3;X|V|pickup|9;Y|T|out|33;Y|V|delivered|63;X|T|out|69;Z|Q|out|70',
'z|cool|2|8;q|top|2|-5;z|cool|3|8;z|cool|4|9;z|cool|4|4;z|top|16|8;q|top|1450|-1',
'E|Z|draft|A & B;F|Z|live|A & B;G|Q|live|A & B;E|X|draft|A & B;G|Q|live|Straße',
'root|;t/.hide|q;t/b.txt|q;a/b.txt|z;a/b.TXT|zz;A/ab.csv|;A/sub/lib.CPP|hi;temp/build/x.hpp|no;.dd/.f|hi;.dd/a/b/c|t',
None,
'file:///new;https://NEW.org/a#Z;https://NEW.org/a#z;HTTPS://new.org/b;file:///new;file:///new;http://a.org/;https://NEW.org/a#Z',
'core|lib;lib|app;app|core;core|app;lib|app;pkg|pkg;a|b;b|a;extra|app',
'Q|A|59|60|active;Z|A|60|61|active;Y|A|59|62|active;X|A|59|62|active;W|B|58|62|canceled;V|B|60|61|active;P|C|1|2|canceled',
]
EXTRA[6] = EXTRA[5]
NUMERIC = {'qty','cents','minute','temp','start','stop','seq','depth','size'}

def records(domain, fixture):
    base = DATA[domain].split(';')
    alt = EXTRA[domain].split(';')
    if fixture=='ordinary': raw=base
    elif fixture=='empty': raw=[]
    elif fixture=='transfer': raw=alt
    elif fixture=='sparse': raw=alt[:1]
    elif fixture=='boundary': raw=base[1::2] if domain in (2,3) else list(reversed(base[::2]))
    else: raise ValueError(fixture)
    rows=[]
    for record in raw:
        fields=record.split('|')
        if domain in (5,6):
            path,payload=fields
            p=PurePosixPath(path)
            fields=[path,p.name,str(p.parent),p.parts[0] if len(p.parts)>1 else '.',len(p.parts)-1,p.suffix[1:].lower(),len(payload.encode()),payload]
        elif domain==7:
            uri=fields[0]; p=urlsplit(uri)
            fields=[uri,p.scheme,p.hostname or '',uri.split('#',1)[0]]
        cols=DOMAINS[domain][1].split()
        assert len(fields)==len(cols),(domain,fields)
        rows.append({k:int(v) if k in NUMERIC else v for k,v in zip(cols,fields)})
    return rows

def source(path, domain, rows):
    if domain in (0,1,8):
        cols=DOMAINS[domain][1].split()
        with path.open('w',newline='') as f:
            writer=csv.writer(f,delimiter=',' if domain==1 else '\t',lineterminator='\n')
            if domain==1: writer.writerow(cols)
            writer.writerows([r[k] for k in cols] for r in rows)
    elif domain==2:
        with sqlite3.connect(path) as db:
            db.execute("create table scans(seq integer primary key, parcel text, depot text,state text,minute integer)")
            db.executemany("insert into scans values(?,?,?,?,?)",((i,*r.values()) for i,r in enumerate(rows,1)))
    elif domain in (3,9):
        path.write_text(json.dumps(rows,ensure_ascii=False))
    elif domain==4:
        root=ET.Element('feed')
        for r in rows:
            node=ET.SubElement(root,'article',{k:v for k,v in r.items() if k!='title'})
            ET.SubElement(node,'title').text=r['title']
        ET.ElementTree(root).write(path,encoding='utf-8',xml_declaration=True)
    elif domain==5:
        with zipfile.ZipFile(path,'w',compression=zipfile.ZIP_DEFLATED) as z:
            z.writestr('unused/',b'')
            for r in rows: z.writestr(r['path'],r['payload'].encode())
    elif domain==6:
        (path/'unused').mkdir(parents=True)
        for r in rows:
            f=path/r['path']; f.parent.mkdir(exist_ok=True,parents=True); f.write_text(r['payload'])
    else:
        lines=['# exported bookmarks','']
        for i,r in enumerate(rows):
            if i%3==1: lines.extend(['# divider',''])
            lines.append(r['uri'])
        path.write_bytes('\r\n'.join(lines).encode())

def expected(task, rows):
    cols=DOMAINS[task['domain']][1].split()
    with sqlite3.connect(':memory:') as db:
        typed=', '.join(k+(' integer' if k in NUMERIC else ' text') for k in cols)
        db.execute('create table t(seq integer,'+typed+')')
        db.executemany('insert into t values('+','.join('?' for _ in range(len(cols)+1))+')',((i,*r.values()) for i,r in enumerate(rows,1)))
        outputs=[]
        for q,fmt in zip(task['queries'],task['formats']):
            results=list(db.execute(q))
            if fmt=='JSON':
                assert all(len(r)==1 and isinstance(r[0],str) for r in results)
                outputs.append([r[0] for r in results])
            else: outputs.append(['\t'.join(map(str,r)) for r in results])
        return outputs
