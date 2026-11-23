"""Test the three predeclared transfer tasks with known correct operation choices."""
import json
from pathlib import Path
import sys
from trial import TASKS, execute, write

work=Path(sys.argv[1]).resolve()
def op(outcome,**params): return dict(outcome=outcome,parameters=params)
group=op('group_rows',keys='0',group_order='asc')
controls={
    'T01':[group,op('aggregate_groups',measure='distinct',value_column=1,result_order='group'),op('ordered_column',column=1)],
    'T02':[group,op('select_group_row',which='first',order_by='2:num:desc',result_order='group'),op('ordered_column',column=1)],
    'T03':[group,op('aggregate_groups',measure='sum',value_column=1,result_order='value_desc'),op('ordered_column',column=0)]
}
for req,operations in controls.items():
    text=TASKS[req]['prompt']
    spec={'input_type':'text/tab-separated-values','roles':[{'id':'r1','text':text,'output_type':'text/plain','content':'whole','multiple':False,
        'requirement':{'runtime':[],'uncovered':[],'operations':operations}}],'responsibilities':[{'id':'r1','text':text}]}
    target=work/('reference-'+req+'.json'); write(target,spec)
    for arm in ('reference-active','reference-staged'):
        execute(req,arm,work,target)
