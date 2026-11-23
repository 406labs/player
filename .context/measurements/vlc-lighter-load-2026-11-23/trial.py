import subprocess,time,socket,json,sys,re,hashlib
from pathlib import Path
ROOT=Path(__file__).resolve().parent
SOCKET='/tmp/player-vlc-comparison/control.sock'
def rc(commands):
    s=socket.socket(socket.AF_UNIX);s.settimeout(.2);s.connect(SOCKET)
    s.sendall((commands+'\n').encode());out=b''
    try:
        while True:
            b=s.recv(65536)
            if not b: break
            out+=b
    except TimeoutError: pass
    s.close();return out.decode()
name,trial=sys.argv[1:]
pid=int(subprocess.check_output(['pgrep','-x',name]).strip())
metadata={'app':name,'pid':pid,'trial':trial,'power_source':subprocess.check_output(['pmset','-g','batt'],text=True)}
metadata['binary_sha256']=hashlib.sha256(Path(f'/Applications/{name}.app/Contents/MacOS/{name}').read_bytes()).hexdigest()
if name=='Player':
    vmmap=subprocess.check_output(['vmmap','-w',str(pid)],text=True,stderr=subprocess.STDOUT)
    (ROOT/f'player-{trial}-vmmap.txt').write_text(vmmap)
    assert '/Applications/Player.app/Contents/Frameworks/libmpv.2.dylib' in vmmap
    assert '/opt/homebrew/Cellar/mpv/' not in vmmap
    env=subprocess.check_output(['ps','eww','-p',str(pid),'-o','command='],text=True)
    assert 'PLAYER_MPV_GPU_TIMERS=' not in env and 'PLAYER_RENDER_STATS=' not in env
    manifest=json.loads(Path('/Applications/Player.app/Contents/Resources/player-mpv-build.json').read_text())
    actual=hashlib.sha256(Path('/Applications/Player.app/Contents/Frameworks/libmpv.2.dylib').read_bytes()).hexdigest()
    assert actual==manifest['bundled_library_sha256']
    metadata['bundled_library_sha256']=actual
    metadata['timer_opt_in_absent']=True
if name=='VLC':
    status=rc('status')
    if "Type 'pause' to continue" in status or 'state: 4' in status:rc('pause')
    rc('seek 30')
time.sleep(5)
windows=json.loads(subprocess.check_output(['/tmp/player-vlc-comparison/windows',str(pid)]))
assert windows['active'] and any(w['onscreen'] and w['bounds']['Width']==1512 and w['bounds']['Height']==949 for w in windows['windows']),windows
metadata['preflight_window']=windows
if name=='VLC':metadata['before']=rc('get_time\nstatus\nvolume\nstats')
else:metadata['playback_preferences']=subprocess.check_output(['defaults','read','com.carlos.player','playbackPreferences'],text=True)
metadata['background_processes_before']=subprocess.check_output(['ps','-axo','pid,pcpu,comm','-r'],text=True).splitlines()[:16]
path=ROOT/f'{name.lower()}-{trial}.jsonl'
with path.open('w') as f: subprocess.run([str(ROOT/'measure'),str(pid),'8'],stdout=f,check=True)
metadata['background_processes_after']=subprocess.check_output(['ps','-axo','pid,pcpu,comm','-r'],text=True).splitlines()[:16]
if name=='VLC':
    metadata['after']=rc('get_time\nstatus\nstats')
    rc('pause')
(ROOT/f'{name.lower()}-{trial}-meta.json').write_text(json.dumps(metadata,indent=2))
rows=[json.loads(s) for s in path.read_text().splitlines()]
states=[r.get('initial',r.get('gpu')) for r in rows]
for state in states:
    assert state['power_source']=='AC Power' and state['cpu_valid']
    assert state['fullscreen_onscreen'] and state['app_active']
    assert state['window_bounds']['Width']==1512 and state['window_bounds']['Height']==949
    assert not state['other_player_playing']
    if name=='Player':assert state['player_playing']
if name=='Player':
    assert 'videoRenderingQuality = efficient;' in metadata['playback_preferences']
    assert re.search(r'\bvolume = 0;',metadata['playback_preferences'])
else:
    def count(text,key):return int(re.search(re.escape(key)+r'\s*:\s*(\d+)',text)[1])
    metadata['displayed_frames']=count(metadata['after'],'frames displayed')-count(metadata['before'],'frames displayed')
    metadata['lost_frames']=count(metadata['after'],'frames lost')-count(metadata['before'],'frames lost')
    # Background load is explicitly authorized. Preserve drop counts rather
    # than selectively excluding a resource run because a frame was late.
    assert metadata['displayed_frames']>900
    (ROOT/f'{name.lower()}-{trial}-meta.json').write_text(json.dumps(metadata,indent=2))
for a,b in zip(states,states[1:]):
    assert b['player_cpu_ticks']>=a['player_cpu_ticks']
    assert b['process_gpu_ns'][str(pid)]>=a['process_gpu_ns'][str(pid)]
a,b=states[0],states[-1];elapsed=b['timestamp']-a['timestamp'];key=str(pid)
summary={'app':name,'trial':trial,'seconds':elapsed,
         'cpu_percent':(b['player_cpu_ticks']-a['player_cpu_ticks'])*b['timebase_numer']/b['timebase_denom']/elapsed/1e7,
         'gpu_percent':(b['process_gpu_ns'][key]-a['process_gpu_ns'][key])/elapsed/1e7}
(ROOT/f'{name.lower()}-{trial}-result.json').write_text(json.dumps(summary,indent=2))
print(json.dumps(summary),flush=True)
