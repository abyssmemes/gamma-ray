// Regression for the old screen-locked ray offset on the Auto 2 grid.
// Evaluate the component at its known alias frequency, not overall contrast.
import fs from 'node:fs';
import {join} from 'node:path';
import assert from 'node:assert/strict';

const root=process.argv[2]??'.build/marsh-demo';
function amplitude(b,x,y,width,height){
    assert.equal(b.toString('ascii',0,2),'BM');
    assert.equal(b.readInt32LE(18),2560);
    assert.equal(b.readInt32LE(22),-1440);
    assert.equal(b.readUInt16LE(28),32);
    const offset=b.readUInt32LE(10),stride=2560*4;
    function at(x,y){
        const k=offset+y*stride+4*x;
        return .2126*b[k+2]+.7152*b[k+1]+.0722*b[k];
    }
    let re=0,im=0,total=0;
    for(let j=0;j<height;j++)for(let i=0;i<width;i++){
        const u=x+i,v=y+j;
        const high=at(u,v)-.25*(at(u-4,v)+at(u+4,v)+at(u,v-4)+at(u,v+4));
        const phase=2*Math.PI*(i*(.75487767-1)+j*(.56984029-1))/4;
        const win=Math.sin(Math.PI*(i+.5)/width)**2*Math.sin(Math.PI*(j+.5)/height)**2;
        re+=Math.cos(phase)*high*win;
        im+=Math.sin(phase)*high*win;
        total+=win;
    }
    return 2*Math.hypot(re,im)/total;
}
for(const id of [1,2]){
    const bmp=fs.readFileSync(join(root,'mist-'+id+'.bmp'));
    const samples=[amplitude(bmp,1270,742,134,70),amplitude(bmp,1610,728,70,68)];
    console.log('Mist',id,samples.map(x=>x.toFixed(3)));
    assert(samples.every(x=>x<.65),'visible 4x lattice in zoomed mist');
}
