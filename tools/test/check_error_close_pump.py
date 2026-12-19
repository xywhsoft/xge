"""Native error-observer close must stop queued event dispatch; baseline reports exit76.
No language/window/network/final delivery.
"""
from pathlib import Path
from xui_test_link import host_objects, host_recording, object_inputs
import argparse,hashlib,json,os,shutil,subprocess,time

def main():
 p=argparse.ArgumentParser(description=__doc__)
 for n in ('root','test-root','engine','static','runtime','out'):p.add_argument('--'+n,type=Path,required=True)
 p.add_argument('--baseline',action='store_true')
 p.add_argument('--static-only',action='store_true')
 a=p.parse_args();root,tests,engine,static,runtime,out=[v.resolve()for v in(a.root,a.test_root,a.engine,a.static,a.runtime,a.out)]
 win=os.name=='nt';cc=Path(shutil.which('gcc')).resolve();sha=lambda p:hashlib.sha256(Path(p).read_bytes()).hexdigest()
 h=json.loads((engine/'build-report.json').read_text(encoding='utf-8'));s=json.loads((static/'build-report.json').read_text(encoding='utf-8'))
 assert h['linked']and h['xrt_mode']=='host'and s['passed']and s['sourceUnchanged']
 image=engine/h['runtime_image'];library=engine/h['import_library']if win else image;archive=static/s['archive']
 source=tests/'tests/xui/xui_error_close_pump_test.c';legacy=root/'tests/xui/xui_input_test.c'
 files=[Path(__file__),cc,source,legacy,image,library,archive,runtime,engine/'build-report.json',static/'build-report.json',engine/'xge_build_config.h',static/'xge_build_config.h',static/'xge_static_xrt_contract.h',*sorted((engine/'host-xrt').glob('*'))]
 files.extend(root/n for n in ('src/xui/core/xui_input.c','src/xui/core/xui_core.c','src/xui/core/xui_callback_owned.c','src/xui/core/xui_internal.h','src/xui/core/xui_widget.c','extlibs/xrt/xrt.h','extlibs/xrt/xrt_config.h'))
 files.extend(sorted((root/'include').glob('*.h')));files.extend(object_inputs(root,engine));inputs={str(f):sha(f)for f in files};out.mkdir(parents=True,exist_ok=False);shutil.copy2(source,out/'testcase.c')
 report=dict(complete=False,passed=False,scope=__doc__,shippingDelivery=False,languageBindingsQualified=False,baseline=a.baseline,networkTests=False,inputs=inputs,rows=[])
 def save():(out/'results.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
 env=dict(os.environ);key='PATH'if win else'LD_LIBRARY_PATH';env[key]=os.pathsep.join((str(engine),str(runtime.parent),env.get(key,'')))
 def no_core():
  import resource
  resource.setrlimit(resource.RLIMIT_CORE,(0,0))
 def run(name,cmd,expected=0):
  cmd=list(map(str,cmd));start=time.monotonic();z=subprocess.run(cmd,cwd=root,env=env,capture_output=True,timeout=120,preexec_fn=None if win else no_core)
  log=out/(name+'.log');log.write_bytes(z.stdout+z.stderr);report['rows'].append(dict(name=name,command=cmd,exitCode=z.returncode,seconds=time.monotonic()-start,logSha256=sha(log)));save();print(name,z.returncode,flush=True);assert z.returncode==expected,log;return z.stdout+z.stderr
 try:
  for kind,folder,lib in(('host',engine,library),('static',static,archive)):
   if a.static_only and kind!='static':continue
   flags=['-std=c11','-Wall','-Wextra','-Werror','-Wno-cast-function-type','-Wno-unused-function','-DXGE_XRT_HOST=1','-include',folder/'xge_build_config.h',*['-I'+str(v)for v in(root,root/'include',folder,engine/'host-xrt')]]
   flags+=['-DXGE_TEST_STATIC=1']if kind=='static'else['-DXGE_DLL=1','-DXUI_DLL=1']if win else[]
   systems=['-l'+n for n in s['system_libraries']]if kind=='static'else[]
   link=[*host_recording(root),archive] if kind=='static' else host_objects(root,engine,out)
   if not win:systems+=['-Wl,-rpath,'+str(engine),'-Wl,-rpath,'+str(runtime.parent),'-ldl','-lm','-pthread']
   for opt in('O0','O2'):
    name=kind+'-'+opt;binary=out/(name+('.exe'if win else''));run(name+'-build',[cc,*flags,'-'+opt,source,*link,runtime,*systems,'-o',binary]);data=run(name,[binary],76 if a.baseline else 0)
    assert (b'queued=1 errors=1'in data)if a.baseline else(b'Error-close pump stopped queued dispatch'in data)
  report.update(complete=True,inputsUnchanged=all(sha(f)==v for f,v in inputs.items()));report['passed']=report['inputsUnchanged'];assert report['passed']
 except Exception as e:report.update(complete=True,passed=False,error=str(e));raise
 finally:save()
if __name__=='__main__':main()
