import os, random, shutil, subprocess, sys, tempfile
src=sys.argv[1]; cli=sys.argv[2]   # usage: fuzz.py <unpack folder> <build_asan/uecore_cli>
env=dict(os.environ, ASAN_OPTIONS='detect_leaks=0:abort_on_error=0', UBSAN_OPTIONS='halt_on_error=0')
bad=0
for rnd in range(4):
    random.seed(1000+rnd); dst='/tmp/fz%d'%rnd; shutil.rmtree(dst,ignore_errors=True); os.makedirs(dst)
    files=[f for f in os.listdir(src) if f.endswith(('.uasset','.uexp','.ubulk'))]
    for f in files:
        b=bytearray(open(os.path.join(src,f),'rb').read())
        r=random.random()
        if r<0.25 and len(b)>8: b=b[:random.randrange(4,len(b))]                       # truncate
        elif r<0.85 and len(b)>8:
            for _ in range(random.randint(1,12)): b[random.randrange(len(b))]=random.randrange(256)   # flip bytes
            if random.random()<0.3:                                                       # poison a 4-byte field with extremes
                i=random.randrange(len(b)-4); b[i:i+4]=random.choice([b'\xff\xff\xff\xff',b'\x00\x00\x00\x80',b'\xff\xff\xff\x7f',b'\x00\x00\x00\x00'])
        open(os.path.join(dst,f),'wb').write(b)
    for cmd in ('audit','texall','scan','classify','meshinfo','glball','glbtexall','modelinfoall','viewsall','acldecode','skelinfoall','animinfoall','timesall','timesdeep','textall'):
        args=[cli,cmd,dst]+([tempfile.mkdtemp()] if cmd in ('glball','glbtexall') else [])
        if cmd=='timesdeep': args=[cli,'timesall',dst,'--deep',','.join(os.listdir(dst))]
        r=subprocess.run(args,capture_output=True,text=True,env=env,timeout=900)
        err=r.stderr
        if r.returncode not in (0,1) or 'ERROR: AddressSanitizer' in err or 'runtime error' in err:
            bad+=1; print('ROUND',rnd,cmd,'rc',r.returncode); print(err[:1500]); break
    shutil.rmtree(dst,ignore_errors=True)
print('fuzz rounds done, problems:',bad)
