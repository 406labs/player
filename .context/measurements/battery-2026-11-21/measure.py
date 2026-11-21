import subprocess, time, json, os, statistics, plistlib
from pathlib import Path
root = Path(__file__).resolve().parent
binaries = {
 'old': '/var/folders/xt/z4hy6c2x6219zl0ybryfht2h0000gn/T/player-battery-install-sg2ksnnd/Previous.app/Contents/MacOS/Player',
 'new': '/Applications/Player.app/Contents/MacOS/Player'
}
def usage(pid):
 return json.loads(subprocess.check_output([str(root/'usage'), str(pid)]))
def battery():
 x=plistlib.loads(subprocess.check_output(['ioreg','-r','-c','AppleSmartBattery','-a']))[0]
 return {'voltage_mv':x.get('Voltage'), 'current_ma':x.get('InstantAmperage'), 'percent':x.get('CurrentCapacity'), 'external':x.get('ExternalConnected')}
def delta(a,b,dt):
 return {k:(b[k]-a[k])/dt for k in a}
results=[]
for trial,version in enumerate(['old','new','new','old','old','new']):
 env=dict(os.environ, PLAYER_SMOKE_OUTPUT=str(root/f'{trial}-smoke.json'))
 log=open(root/f'{trial}-{version}.log','w')
 p=subprocess.Popen([binaries[version], '--smoke-test','--headless','--stay-open',str(root/'fixture.mkv')],env=env,stdout=log,stderr=log)
 try:
  # The shared smoke sequence plays, pauses/seeks, reloads, then remains paused.
  time.sleep(1)
  t=time.monotonic(); a=usage(p.pid)
  time.sleep(2.5)
  b=usage(p.pid); elapsed=time.monotonic()-t
  playing=delta(a,b,elapsed)
  # Wait until both versions have completed the identical sequence.
  deadline=time.monotonic()+20
  while not (root/f'{trial}-smoke.json').exists():
   if p.poll() is not None: raise RuntimeError('App exited early')
   if time.monotonic()>deadline: raise RuntimeError('Smoke sequence did not finish')
   time.sleep(.2)
  smoke=json.loads((root/f'{trial}-smoke.json').read_text())
  assert smoke['videoRendered'] and smoke['playing'] and smoke['paused'] and smoke['seek'], smoke
  time.sleep(2)
  t=time.monotonic(); a=usage(p.pid)
  time.sleep(10)
  b=usage(p.pid); elapsed=time.monotonic()-t
  row={'trial':trial,'version':version,'playing_per_second':playing,'paused_per_second':delta(a,b,elapsed),'battery':battery()}
  results.append(row)
  (root/'results.json').write_text(json.dumps(results,indent=2))
  print(json.dumps(row),flush=True)
 finally:
  p.terminate()
  try: p.wait(timeout=5)
  except subprocess.TimeoutExpired: p.kill(); p.wait()
  log.close()
summary={}
for version in binaries:
 summary[version]={phase:{key:statistics.mean(r[phase][key] for r in results if r['version']==version) for key in results[0][phase]} for phase in ['playing_per_second','paused_per_second']}
(root/'summary.json').write_text(json.dumps(summary,indent=2))
print('SUMMARY',json.dumps(summary),flush=True)
