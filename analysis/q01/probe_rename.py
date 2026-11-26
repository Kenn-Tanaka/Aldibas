"""Probe handle-based atomic rename into absent and existing destinations."""
import ctypes, ctypes.wintypes as w, os, pathlib, tempfile, sys
k=ctypes.WinDLL('kernel32',use_last_error=True)
k.CreateFileW.argtypes=[w.LPCWSTR,w.DWORD,w.DWORD,w.LPVOID,w.DWORD,w.DWORD,w.HANDLE];k.CreateFileW.restype=w.HANDLE
k.SetFileInformationByHandle.argtypes=[w.HANDLE,ctypes.c_int,w.LPVOID,w.DWORD];k.SetFileInformationByHandle.restype=w.BOOL
k.CloseHandle.argtypes=[w.HANDLE]
class Rename(ctypes.Structure):
 _fields_=[('replace',w.BOOL),('root',w.HANDLE),('length',w.DWORD),('name',w.WCHAR*1)]
def winrename(src,dst,replace):
 h=k.CreateFileW('\\\\?\\'+str(src),0x40000000|0x10000,1,None,3,0x80,None)
 if h==ctypes.c_void_p(-1).value: return 'create_error',ctypes.get_last_error()
 try:
  name='\\\\?\\'+str(dst);raw=name.encode('utf-16-le'); size=Rename.name.offset+len(raw)+2
  buf=ctypes.create_string_buffer(size);info=Rename.from_buffer(buf);info.replace=replace;info.root=None;info.length=len(raw);ctypes.memmove(ctypes.addressof(buf)+Rename.name.offset,raw,len(raw))
  ok=k.SetFileInformationByHandle(h,3,buf,size);return ('ok',0) if ok else ('rename_error',ctypes.get_last_error())
 finally:k.CloseHandle(h)
for location in sys.argv[1:]:
 with tempfile.TemporaryDirectory(dir=location) as temp:
  root=pathlib.Path(temp);print('location',location)
  for existing in (False,True):
   src=root/f'src{existing}';dst=root/f'dst{existing}';src.write_bytes(b'new')
   if existing:dst.write_bytes(b'old')
   result=winrename(src,dst,True)
   print('handle rename existing=',existing,'result=',result,'src=',src.exists(),'destination=',dst.read_bytes() if dst.exists() else None)
  for existing in (False,True):
   src=root/f'psrc{existing}';dst=root/f'pdst{existing}';src.write_bytes(b'new')
   if existing:dst.write_bytes(b'old')
   try:os.replace(src,dst);result='ok'
   except OSError as e:result=f'error winerror={e.winerror}'
   print('os.replace existing=',existing,'result=',result,'src=',src.exists(),'destination=',dst.read_bytes() if dst.exists() else None)


  src=root/'locked-src';dst=root/'locked-dst';src.write_bytes(b'new');dst.write_bytes(b'old')
  lock=k.CreateFileW('\\\\?\\'+str(dst),0x80000000,1,None,3,0x80,None)
  if lock==ctypes.c_void_p(-1).value: raise OSError(ctypes.get_last_error(),'destination lock')
  try:
   result=winrename(src,dst,True)
   print('handle rename locked destination result=',result,'src=',src.exists(),'destination=',dst.read_bytes())
  finally:k.CloseHandle(lock)
  print('handle rename after unlock result=',winrename(src,dst,True),'destination=',dst.read_bytes())
