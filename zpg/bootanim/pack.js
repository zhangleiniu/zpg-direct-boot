// Packs desc.txt and part*/ into bootanimation.zip (Android needs it uncompressed). Usage: node pack.js <output file>
const fs=require('fs'),path=require('path');process.chdir(__dirname);
const T=[];for(let n=0;n<256;n++){let c=n;for(let k=0;k<8;k++)c=c&1?0xedb88320^(c>>>1):c>>>1;T[n]=c>>>0}
const crc=b=>{let c=~0>>>0;for(const v of b)c=(T[(c^v)&255]^(c>>>8))>>>0;return(~c)>>>0};
const names=['desc.txt'];for(const p of fs.readdirSync('.').filter(x=>/^part\d+$/.test(x)).sort())for(const f of fs.readdirSync(p).sort())names.push(p+'/'+f);
const out=[],cd=[];let o=0;for(const n of names){const d=fs.readFileSync(n),h=Buffer.alloc(30),c=Buffer.alloc(46);
h.writeUInt32LE(0x04034b50);h.writeUInt16LE(10,4);h.writeUInt32LE(crc(d),14);h.writeUInt32LE(d.length,18);h.writeUInt32LE(d.length,22);h.writeUInt16LE(n.length,26);
c.writeUInt32LE(0x02014b50);c.writeUInt16LE(10,4);h.copy(c,6,4,30);c.writeUInt32LE(o,42);out.push(h,Buffer.from(n),d);cd.push(c,Buffer.from(n));o+=30+n.length+d.length}
const C=Buffer.concat(cd),e=Buffer.alloc(22);e.writeUInt32LE(0x06054b50);e.writeUInt16LE(names.length,8);e.writeUInt16LE(names.length,10);e.writeUInt32LE(C.length,12);e.writeUInt32LE(o,16);
fs.writeFileSync(path.resolve(process.argv[2]),Buffer.concat([...out,C,e]));
