// QHD closeup from inspectMarshStability. The opening behind the reeds
// must retain the light scattered between the camera and the lantern.
import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';

const image=readFileSync(process.argv[2]??'.build/marsh-demo/stable-zoom.bmp');
assert.equal(image.toString('ascii',0,2),'BM');
assert.equal(image.readInt32LE(18),2560);
assert.equal(image.readInt32LE(22),-1440);
assert.equal(image.readUInt16LE(28),32);
const start=image.readUInt32LE(10);
function median(left){
    const values=[];
    for(let y=510;y<630;y++)for(let x=left;x<left+78;x++){
        const i=start+(y*2560+x)*4;
        values.push((54*image[i+2]+183*image[i+1]+19*image[i]+128)>>8);
    }
    values.sort((a,b)=>a-b);
    return values[values.length/2];
}
const left=median(1367),gap=median(1445),right=median(1523);
console.log('Lantern fog luma (left, gap, right)',left,gap,right);
assert(gap>=.8*(left+right)/2&&gap>12,'dark hole in lantern scattering');
