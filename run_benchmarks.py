#!/usr/bin/env python3
"""Run all eight Thread-Metric benchmarks on FreeRTOS, then restore a verified flash backup."""
import argparse, csv, json, os, re, select, subprocess, sys, termios, time, tty
from pathlib import Path
P=Path(__file__).resolve().parent
TOOL=str(P/'tools/picotool')
names=(P/'names.txt').read_text().splitlines()
parser=argparse.ArgumentParser()
parser.add_argument('--samples',type=int,default=3)
parser.add_argument('--restore-only',action='store_true')
args=parser.parse_args()
if args.samples<1: parser.error('--samples must be positive')

def tool(*params, quiet=False):
    result=subprocess.run([TOOL,*map(str,params)],capture_output=True,text=True)
    with (P/'picotool.log').open('a') as f:
        f.write(repr(params)+'\n'+result.stdout+result.stderr)
    if not quiet or result.returncode: print(result.stdout+result.stderr,end='',flush=True)
    result.check_returncode()

def bootsel():
    probe=subprocess.run([TOOL,'info'],capture_output=True)
    if probe.returncode: tool('reboot','-u','-f')
    deadline=time.monotonic()+15
    while time.monotonic()<deadline:
        probe=subprocess.run([TOOL,'info'],capture_output=True)
        if probe.returncode==0: return
        time.sleep(.5)
    raise RuntimeError('BOOTSEL unavailable: '+probe.stdout.decode(errors='replace'))

def load(image):
    bootsel(); tool('load','-v',image,quiet=True); tool('reboot'); time.sleep(2)

def serial():
    deadline=time.monotonic()+15
    while time.monotonic()<deadline:
        try:
            fd=os.open('/dev/ttyACM0',os.O_RDWR|os.O_NOCTTY|os.O_NONBLOCK)
            tty.setraw(fd,termios.TCSANOW)
            return fd
        except FileNotFoundError: time.sleep(.2)
    raise TimeoutError('Serial port did not reappear')

def receive(fd, done, timeout, log):
    data=''; deadline=time.monotonic()+timeout
    while time.monotonic()<deadline:
        if select.select([fd],[],[],.25)[0]:
            chunk=os.read(fd,65536)
            if not chunk: raise RuntimeError('USB serial disconnected')
            decoded=chunk.decode(errors='replace'); data+=decoded
            print(decoded,end='',flush=True); log.write(decoded); log.flush()
            if done(data): return data
    raise TimeoutError('Timed out waiting for benchmark output; see results.log')

backup=P/'original-flash.bin'
if args.restore_only:
    if not backup.exists(): raise SystemExit('No benchmark backup exists.')
    load(backup); raise SystemExit('Original flash restored and verified.')
# Preserve each run separately, and never overwrite the backup.
run_id=time.strftime('%Y%m%d-%H%M%S')
rows=[]
with (P/'results.log').open('a') as log:
    log.write('\nRUN '+run_id+' samples='+str(args.samples)+' duration_seconds=30\n'); log.flush()
    bootsel()
    if not backup.exists():
        tool('save','-a','-v',backup,quiet=True)
    else:
        # Ensure the preserved image matches the currently installed firmware before proceeding.
        tool('verify',backup,quiet=True)
    try:
        load(P/'build/pico2_freertos_app.uf2')
        for index,name in enumerate(names):
            if index:
                bootsel(); tool('reboot'); time.sleep(2)
            print('\nBENCHMARK',name,flush=True); log.write('\nBENCHMARK '+name+'\n')
            fd=serial()
            try:
                receive(fd,lambda d:'READY:' in d,15,log)
                os.write(fd,bytes([ord('A')+index]))
                pattern=r'Time Period Total:\s*(\d+)\s*\r?\n'
                out=receive(fd,lambda d:len(re.findall(pattern,d))>=args.samples,30*args.samples+20,log)
                if 'ERROR:' in out: raise RuntimeError('Upstream benchmark validation failed: '+name)
                totals=[int(v) for v in re.findall(pattern,out)][:args.samples]
                if any(v<=0 for v in totals): raise RuntimeError('Zero throughput: '+name)
                for sample,total in enumerate(totals,1):
                    rows.append(dict(benchmark=name,sample=sample,seconds=30,total=total,operations_per_second=total/30,us_per_counted_operation=30e6/total))
                print('MEAN:',name,sum(totals)/(30*len(totals)),'counted operations/s',flush=True)
                with (P/'summary.csv').open('w') as f:
                    w=csv.DictWriter(f,fieldnames=list(rows[0])); w.writeheader(); w.writerows(rows)
            finally: os.close(fd)
    except BaseException as exc:
        print('Benchmark run failed:',repr(exc),flush=True)
        raise
    finally:
        try:
            load(backup)
            print('Original flash restored and verified.',flush=True)
            log.write('Original flash restored and verified.\n'); log.flush()
        except Exception as exc:
            print('RESTORE FAILED:',repr(exc),flush=True)
            print('Hold BOOTSEL while reconnecting USB, then run this script with --restore-only.',flush=True)
            raise
print('All eight benchmarks completed. Results:',P/'summary.csv',flush=True)
