import subprocess,time,sys
from pathlib import Path
root=Path(__file__).resolve().parent
s=Path('/tmp/player-vlc-comparison/control.sock')
assert subprocess.run(['pgrep','-x','VLC'],capture_output=True).returncode != 0
s.unlink(missing_ok=True)
subprocess.run(['open','-n','/Applications/VLC.app','--args','--ignore-config',
    '--no-macosx-recentitems','--no-macosx-mediakeys','--macosx-control-itunes=0',
    '--no-metadata-network-access','--no-video-title-show','--extraintf=oldrc',
    '--rc-fake-tty','--rc-unix='+str(s),'--avcodec-hw=any','--auhal-volume=0',
    '--sub-track=0','--fullscreen','--macosx-nativefullscreenmode','--file-logging',
    '--logfile='+str(root/f'vlc-{sys.argv[1]}-playback.log'),'--verbose=2',
    '/tmp/player-vlc-comparison/Playback comparison.mkv'],check=True)
for i in range(50):
    if s.exists():break
    time.sleep(.1)
assert s.exists()
