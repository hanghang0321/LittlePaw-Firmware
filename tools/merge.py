"""Create and independently check a LittlePaw Mini M13 or Full A2.5 application image. Reads local build files only."""
from pathlib import Path
import os,struct,sys,json,hashlib,functools,operator
if not __debug__: raise SystemExit("Run with assertions enabled")
root=Path.cwd()
build=root/'build'
def sha(b):return hashlib.sha256(b).hexdigest()
def examine(b):
    assert b[0]==0xe9 and b[1] in range(1,17) and b[2]==2 and b[3]==0x40
    assert b[12:14]==bytes((9,0)) and b[23]==1
    assert hashlib.sha256(b[:-32]).digest()==b[-32:]
    i=24;xor=0xef
    for _ in range(b[1]):
        addr,n=struct.unpack_from('<II',b,i); i+=8
        assert n%4==0 and i+n<=len(b)-33
        xor=functools.reduce(operator.xor,b[i:i+n],xor);i+=n
    assert i//16*16+15==len(b)-33 and xor==b[-33]
    return {'bytes':len(b),'segments':b[1],'xor':hex(xor),'sha256':sha(b)}
def table(b):
    entries={}
    for i in range(0,len(b),32):
        magic,t,sub,off,sz,label,flags=struct.unpack_from('<HBBII16sI',b,i)
        if magic==0xebeb:
            assert hashlib.md5(b[:i]).digest()==b[i+16:i+32] and set(b[i+32:])=={255}
            break
        assert magic==0x50aa and not flags
        entries[label.rstrip(b'\0').decode('ascii')]=[t,sub,off,sz]
    assert entries=={'nvs':[1,2,0x9000,0x6000],'phy_init':[1,1,0xf000,0x1000],'factory':[0,0,0x10000,0x600000],'model':[1,0x82,0x610000,0x400000]}
    return entries
def compare_model(blob):
    count,model,n=struct.unpack_from('<I32sI',blob,0)
    assert count==1 and model.rstrip(b'\0')==b'vadnet1_medium' and n==3
    ref=root/'managed_components/espressif__esp-sr/model/vadnet_model/vadnet1_medium'
    offset=40+n*40
    entries={}
    for i in range(n):
        name,off,size=struct.unpack_from('<32sII',blob,40+40*i)
        name=name.rstrip(b'\0').decode('ascii')
        assert name in ('vadn1_data','vadn1_index','_MODEL_INFO_')
        assert off==offset and size>0 and blob[off:off+size]==(ref/name).read_bytes()
        entries[name]=size
        offset+=size
    assert offset==len(blob) and len(entries)==3
    return {'bytes':len(blob),'sha256':sha(blob),'entries':entries}
def main():
    args=sys.argv[1:]
    if args not in (['mini'],['full']):raise SystemExit('Usage: from mini or full directory, python ../tools/merge.py mini|full')
    key=args[0]
    name={'mini':'LittlePaw-Mini-M13-Voice-0x0.bin','full':'LittlePaw-Full-A2.5-Voice-0x0.bin'}[key]
    a=json.loads((build/'flasher_args.json').read_text())
    assert a['extra_esptool_args']['chip']=='esp32s3'
    assert a['flash_settings']=={'flash_mode':'dio','flash_size':'16MB','flash_freq':'40m'}
    media={int(offs,0):(build/f).read_bytes()for offs,f in a['flash_files'].items()}
    assert set(media)=={0,0x8000,0x10000,0x610000}
    assert len(media[0])<0x8000 and len(media[0x8000])<=0x1000
    assert len(media[0x10000])<0x600000 and len(media[0x610000])<=0x400000
    image=bytearray([255])*(0x610000+len(media[0x610000]))
    for offset,val in media.items():image[offset:offset+len(val)]=val
    assert set(image[0x9000:0x10000])=={255}
    assert set(image[0x10000+len(media[0x10000]):0x610000])=={255}
    cfg=(root/'sdkconfig').read_text().splitlines()
    for flag in ['CONFIG_IDF_TARGET="esp32s3"','CONFIG_SPIRAM_MODE_OCT=y',
                 'CONFIG_SPIRAM_SPEED_80M=y','# CONFIG_SPIRAM_IGNORE_NOTFOUND is not set',
                 'CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y','CONFIG_APP_REPRODUCIBLE_BUILD=y',
                 'CONFIG_SR_VADN_VADNET1_MEDIUM=y',
                 '# CONFIG_SECURE_BOOT is not set','# CONFIG_SECURE_FLASH_ENC_ENABLED is not set']:
        assert flag in cfg,flag
    assert not any(line.startswith("CONFIG_PICO_AP_PASSWORD=") for line in cfg)
    assert b"LPSETUP " in image and b"LP-PAIR?" in image
    desc=media[0x10000][32:288]
    assert desc[:4]==bytes.fromhex("3254cdab")
    assert desc[16:48].split(b"\0")[0]==b"1.0.0"
    project=desc[48:80].split(b"\0")[0].decode("ascii")
    assert project=="littlepaw_"+key,"Incorrect board or build directory"
    assert (b"LittlePaw-"+key.capitalize().encode()+b"-") in media[0x10000]
    assert b'Authorization: Bearer %s' in image
    if key=="mini":
        assert b'MINI deep sleep.' in image and b'PWR SYS=' in image
        gains=[82,21,24]
    else:
        assert b'MINI deep sleep.' not in image
        gains=[70,24,30]
    for label,value in zip(["VOLUME","MIC_DB","REF_DB"],gains):
        assert "CONFIG_PICO_%s=%d"%(label,value) in cfg
    # mbedTLS includes the PEM parser's own NUL-terminated delimiter strings.
    # Reject delimiters followed by actual material instead of those literals.
    import re
    for label in re.finditer(rb"-----BEGIN (?:[A-Z0-9 ]+ )?PRIVATE KEY-----", image):
        assert image[label.end()] == 0, "Unexpected key material after PEM header"


    meta={'profile':key,'project':project,'offset':0,'mode':'DIO','flash_mhz':40,'nvs_and_phy_blank':True,'file':name,'bytes':len(image),'sha256':sha(image),'last_byte':hex(len(image)-1),
          'boot':examine(media[0]),'app':examine(media[0x10000]),'partitions':table(media[0x8000]),
          'model':compare_model(media[0x610000])}
    (build/name).write_bytes(image)
    (build/'image-check.json').write_text(json.dumps(meta,indent=2)+'\n',encoding='utf8')
    print(name,meta['bytes'],meta['sha256'])
if __name__=='__main__':main()
