// Vertical slice of a corridor and a yard. Unitless density per cell, bottom row first.
// Shared by the offline viewer and the Node tests. One tick is 1/30 s.
class CorridorAir {
  width=120; height=32; wall=80; opening=22;
  door=false; extract=false; wet=false; gust=0; tick=0;
  field(){return new Float32Array(this.width*this.height);}
  smoke=this.field(); dust=this.field(); sand=this.field();
  scratch=this.field(); vx=this.field(); vy=this.field();
  grains=Array.from({length:320},()=>({life:0}));
  cursor=0;
  grain(x,sand){
    const n=this.cursor++,p=this.grains[n%this.grains.length];
    // Reproducible variation without consuming the game's random sequence.
    const u=(n*.618034)%1,v=(n*.414214)%1;
    p.sand=sand;p.x=x+u;p.y=.1;
    p.vx=sand?-.14*u:(v-.5)*.52;
    p.vy=(sand?.17:.23)+u*.36;p.life=sand?44:90;
  }
  moveGrains(){
    for(const p of this.grains){
      if(!p.life)continue;
      const i=Math.floor(p.y)*this.width+Math.floor(p.x);
      p.vx+=.14*(this.vx[i]-p.vx);
      p.vy+=.10*(this.vy[i]-p.vy)-(p.sand?.038:.009);
      const x=p.x+Math.max(-.5,Math.min(.5,p.vx));
      const y=p.y+Math.max(-.5,Math.min(.5,p.vy));
      if(x<0||x>=this.width||y<0||y>=this.height){p.life=0;continue}
      if((x<this.wall)!==(p.x<this.wall)&&(!this.door||Math.max(y,p.y)>=this.opening))p.vx=0;
      else p.x=x;
      p.y=y;p.life--;
    }
  }

  // An impulse moves existing material. Only a source can add mass.
  impulse(x,y,power=1){
    const r=14;
    for(let j=Math.max(0,y-r);j<=Math.min(y+r,this.height-1);j++){
      for(let i=Math.max(0,x-r);i<=Math.min(x+r,this.width-1);i++){
        if((i<this.wall)!==(x<this.wall) && (!this.door||Math.max(j,y)>=this.opening))continue;
        const dx=i-x,dy=j-y,d=Math.hypot(dx,dy);
        if(d>=r||!d)continue;
        const k=power*(1-d/r)**2/d, n=j*this.width+i;
        this.vx[n]+=dx*k;
        this.vy[n]+=dy*k;
      }
    }
  }
  pulse(){
    this.impulse(36,14,1.7);
    for(let y=11;y<=17;y++)for(let x=35;x<=42;x++){
      const i=y*this.width+x;
      this.smoke[i]+=1.2*Math.exp(-((x-38)**2+(y-14)**2)/4);
      this.vx[i]+=.45;
    }
  }
  land(){
    this.impulse(31,0,1.4);
    if(this.wet)return;
    for(let x=25;x<=37;x++){
      this.dust[x]+=.95;
      this.vy[x]+=.4;
      for(let n=0;n<5;n++)this.grain(x,false);
    }
  }
  // Exchange across cell faces. Clamp each component to keep the total
  // outgoing fraction below one, including the four diffusion terms.
  transport(a,rise,decay,diffusion){
    const {width:w,height:h,wall,opening,door,vx,vy,scratch:b}=this;
    b.set(a);
    for(let y=0,i=0;y<h;y++)for(let x=0;x<w;x++,i++){
      const m=a[i];
      if(x===w-1){
        b[i]-=m*.16;
      }else if(x!==wall-1||(door&&y<opening)){
        const u=Math.max(-.25,Math.min(.25,(vx[i]+vx[i+1])*.5));
        const flux=u*(u>0?m:a[i+1])+diffusion*(m-a[i+1]);
        b[i]-=flux;b[i+1]+=flux;
      }
      if(y<h-1){
        const v=Math.max(-.14,Math.min(.14,(vy[i]+vy[i+w])*.5+rise));
        const flux=v*(v>0?m:a[i+w])+diffusion*(m-a[i+w]);
        b[i]-=flux;b[i+w]+=flux;
      }
      if(y===0&&rise<0)b[i]+=rise*m;
      if(this.extract&&y===h-1&&x>=56&&x<70)b[i]-=.16*m;
    }
    for(let i=0;i<a.length;i++)a[i]=Math.max(0,b[i])*decay;
  }
  step(){
    const {width:w,height:h,wall,door,opening,vy,vx}=this;
    const wind=Math.min(1,this.gust/20);
    for(let y=0,i=0;y<h;y++)for(let x=0;x<w;x++,i++){
      const inside=x<wall;
      const flow=inside?(door&&y<opening?Math.min(1,x/32):0):1;
      const draft=flow*(.20-.52*wind);
      const fan=inside&&this.extract?1:0;
      const lift=Math.sin(.22*x+.055*this.tick)*Math.cos(.14*y);
      vx[i]=.87*vx[i]+.13*(draft+fan*.23*Math.tanh((63-x)/10)+.042*lift);
      vy[i]=.87*vy[i]+.13*(.054*lift+fan*.13);
      if(!y&&x>=94&&x<113&&wind>.3&&!this.wet){
        if((x+this.tick)%5===0)this.grain(x,true);
        this.sand[i]+=.047*wind;
        this.dust[i]+=.011*wind;
        vy[i]+=.13*wind;
      }
      if(y>0&&y<4&&x>=89&&wind)vy[i]+=.045*wind*(1-y/4);
    }
    this.transport(this.smoke,.033,.996,.046);
    this.transport(this.dust,-.025,.994,.04);
    this.transport(this.sand,-.12,.99,.018);
    this.moveGrains();
    this.gust=Math.max(0,this.gust-1);
    this.tick++;
  }
}
if(typeof module!=='undefined')module.exports=CorridorAir;
