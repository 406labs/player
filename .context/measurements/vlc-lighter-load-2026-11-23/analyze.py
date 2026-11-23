import json,statistics
from pathlib import Path
root=Path(__file__).resolve().parent
rows=[]
for app in ['player','vlc']:
    for trial in [1,2,3]:
        result=json.loads((root/f'{app}-{trial}-result.json').read_text())
        raw=[json.loads(s) for s in (root/f'{app}-{trial}.jsonl').read_text().splitlines()]
        states=[r.get('initial',r.get('gpu')) for r in raw]
        assert len(states)==9
        pid=str(states[0]['pid'])
        for state in states:
            assert state['cpu_valid'] and state['power_source']=='AC Power'
            assert state['fullscreen_onscreen'] and state['app_active']
            assert state['window_bounds']['Width']==1512 and state['window_bounds']['Height']==949
            assert not state['other_player_playing']
            if app=='player': assert state['player_playing']
        for a,b in zip(states,states[1:]):
            assert b['timestamp']>a['timestamp'] and b['player_cpu_ticks']>=a['player_cpu_ticks']
            assert b['process_gpu_ns'][pid]>=a['process_gpu_ns'][pid]
        result['metadata']=json.loads((root/f'{app}-{trial}-meta.json').read_text())
        rows.append(result)
summary={}
for app in ['Player','VLC']:
    group=[r for r in rows if r['app']==app]
    summary[app]={key:{'mean':statistics.mean(r[key] for r in group),
                       'min':min(r[key] for r in group),'max':max(r[key] for r in group)}
                  for key in ['cpu_percent','gpu_percent']}
summary['ratios']={key:summary['Player'][key]['mean']/summary['VLC'][key]['mean'] for key in ['cpu_percent','gpu_percent']}
(root/'results.json').write_text(json.dumps(rows,indent=2))
(root/'summary.json').write_text(json.dumps(summary,indent=2))
print(json.dumps(summary,indent=2))
