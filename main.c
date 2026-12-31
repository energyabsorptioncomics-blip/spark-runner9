#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspaudiolib.h>
#include <math.h>
#include <string.h>
#include <pspiofilemgr.h>
#include <psppower.h>

PSP_MODULE_INFO("SparkRunner", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);


#define NL 3
#define WATER (-5.0f)
/* flags: 1 enemies, 2 spring, 4 checkpoint, 8 sparks, 16 enemy chain across the gap, 32 water */
typedef struct { short gap,len; signed char x,hw,dy,curve,mv; short f; } Ch;
static const Ch L0[]={   /* town: walled streets, ramps, rooftops */
 {0,100,0,9,0,0,0,1032},{0,90,0,9,-16,50,0,1033},{0,70,0,8,0,0,0,1160},{0,30,0,8,20,0,0,1024},{0,80,0,9,0,-60,0,3081},
 {0,24,0,7,8,0,0,128},{26,80,0,8,-8,0,0,12},{0,120,0,1,-14,70,0,256},{0,90,0,9,0,90,0,1161},{10,40,-3,4,2,0,0,9},
 {10,40,3,4,2,0,0,8},{10,40,-3,4,2,0,0,2},{18,70,0,7,6,0,0,2060},{0,110,0,10,-24,-90,0,1152},{0,32,0,9,22,0,0,1024},
 {0,100,0,9,0,40,0,1037},{30,60,0,6,0,0,0,24},{0,90,0,6,0,-80,0,2057},{12,30,0,4,0,0,5,8},{12,30,0,4,0,0,4,8},
 {12,60,0,7,0,0,0,12},{0,120,0,10,-20,100,0,1161},{0,90,0,8,0,0,0,1032}};
static const Ch L1[]={   /* jungle canyon, then the flooded temple from stretch 9 */
 {0,100,0,10,0,0,0,1032},{0,80,0,9,-14,-70,0,1033},{0,60,0,8,0,0,0,1160},{0,30,0,8,18,0,0,1024},{0,90,0,10,0,80,0,3081},
 {0,130,0,1,-14,-60,0,256},{0,60,0,8,0,0,0,12},{8,14,0,3,0,0,0,512},{8,14,3,3,1,0,0,520},{10,90,0,9,0,0,0,1036},
 {0,60,0,8,-14,40,0,1152},{0,80,0,8,0,0,0,1064},{0,70,0,8,0,-90,0,3113},{9,30,-3,4,1,0,0,40},{9,30,3,4,1,0,0,41},
 {9,60,0,7,0,0,0,164},{0,30,0,8,20,0,0,1024},{0,90,0,9,0,60,0,1161},{30,60,0,6,0,0,0,24},{8,14,0,3,0,0,0,512},
 {8,14,-3,3,0,0,0,520},{8,14,0,3,1,0,0,512},{9,80,0,8,0,0,0,2060},{0,140,0,1,-10,90,0,256},{0,100,0,10,0,-50,0,1033},
 {0,90,0,9,0,0,0,1032}};
static const Ch L2[]={   /* shoreline runs, cliffs and sea rails */
 {0,120,0,11,0,0,0,1032},{0,140,0,11,0,70,0,1161},{0,120,0,10,0,-90,0,3081},{0,50,0,8,0,0,0,1160},{0,28,0,8,16,0,0,1024},
 {0,80,0,7,0,0,0,12},{0,110,0,1,-8,50,0,256},{0,60,0,8,0,0,0,12},{10,26,-3,4,0,0,0,8},{10,26,3,4,0,0,0,9},
 {10,26,0,4,0,0,5,8},{10,60,0,7,0,0,0,132},{0,90,0,8,-16,-60,0,137},{0,150,0,11,0,100,0,1033},{30,60,0,6,0,0,0,24},
 {0,110,0,10,0,-100,0,3080},{0,20,0,8,8,0,0,1152},{26,90,0,9,-8,0,0,13},{8,14,0,3,0,0,0,512},{8,14,3,3,0,0,0,520},
 {8,14,0,3,0,0,0,512},{9,130,0,11,0,-70,0,3209},{0,120,0,1,-6,80,0,256},{0,140,0,11,6,60,0,1033},{0,90,0,9,0,0,0,1032}};
typedef struct { const char *name; const Ch *c; int n; } Level;
static const Level lv[NL]={{"Windmill Run",L0,sizeof L0/sizeof *L0},{"Labyrinth Temple",L1,sizeof L1/sizeof *L1},{"Mystic Coast",L2,sizeof L2/sizeof *L2}};

typedef struct { float z0,z1,x,hw,y0,y1,mv; int water, kind; } Plat;
typedef struct { float x,y,z; int type,off; } Ob;    /* 1 enemy 2 spark 3 spring 4 checkpoint 5 bubble */
static Plat pl[128]; static Ob ob[1200]; static int nm, mat, lastmat;
static float cx[4000],cz[4000],ch_[4000], len;
static int cur,np,nob,ticks;
#define QT 55
static int spr,qte,qstep,qt,qseed,spin;
static float px,pz;
static struct { float x,y,z,vx,vy,vz; int t; } shot[8];
static float energy, cr[128], face,qx,qy,qz,qty,qp,rc,rs;
static float sn_[4000],cs_[4000],sun_[4000],kx,ky,kz;   /* path tables, camera in track space */

/* music: original two-voice tune + kick drum; optional own WAVs override it */
static volatile int sfxT,sfxF,track,rew;
static SceUID wav[NL];
static void audio(void *buf,unsigned n,void *u) {
    static const short mel[NL][32]={
     {523,0,659,784,880,784,659,0,587,659,784,0,659,587,523,0,698,0,880,1047,988,880,784,0,659,784,880,784,659,587,523,0},
     {330,0,392,0,494,440,392,0,370,0,440,0,392,330,294,0,330,392,494,587,554,0,494,0,440,392,370,440,330,0,0,0}};
    static const short bas[NL][8]={{131,131,98,98,175,175,131,98},{82,82,73,73,82,98,110,82}};
    static unsigned t,a,a2,b,k;
    short *o=buf; int c=track,got=0;
    if (wav[c]>=0) {
        if (rew) { sceIoLseek(wav[c],44,PSP_SEEK_SET); rew=0; }
        got=sceIoRead(wav[c],buf,n*4);
        if (got<(int)(n*4)) rew=1;
        if (got<0) got=0;
        memset((char*)buf+got,0,n*4-got);
    }
    for (unsigned i=0;i<n;i++,t++) {
        int l,r;
        if (wav[c]>=0) { l=o[i*2]*3/4; r=o[i*2+1]*3/4; }
        else {
            unsigned st=t/(c?8000:6200), pos=t%(c?8000:6200);
            int m=mel[c][st&31];
            a+=m; a2+=bas[c][(st/4)&7];
            int env=1400-(int)(pos/6); if (env<300) env=300;
            int v=m?((a%44100<15000)?env:-env):0;
            int q=(int)(a2%44100)/12-1800;
            int d=0;
            if (!(st&1) && pos<1500) { k+=200-pos/10; d=(k%44100<22050)?1800:-1800; }
            l=v+q+d; r=v*3/4+q+d;
        }
        if (sfxT>0) { b+=sfxF==520 ? 420+(3000-sfxT)/4 : (sfxF==1320 && sfxT<1900) ? 1976 : sfxF;  /* jump sweeps up, pickup chimes */ int v=(b%44100<22050)?2500:-2500; v=v*sfxT/3000; l+=v; r+=v; sfxT--; }
        o[i*2]=l; o[i*2+1]=r;
    }
}
static void beep(int f) { sfxF=f; sfxT=3000; }

/* ---------- graphics: boxes bent along the track, with pre-set sun + shade ---------- */
static unsigned int __attribute__((aligned(16))) list[262144];
typedef struct { float u,v; unsigned c; float x,y,z; } V;
typedef struct { unsigned c; float x,y,z; } S;
static unsigned tone(unsigned c,int k) {
    int r=(c&255)*k/100, g=((c>>8)&255)*k/100, b=((c>>16)&255)*k/100;
    if (r>255) r=255; if (g>255) g=255; if (b>255) b=255;
    return (c&0xff000000)|b<<16|g<<8|r;
}
static void W(float x,float y,float z,ScePspFVector3 *o) {   /* track space -> world */
    int i=(int)(z/2); if (i<0) i=0; if (i>3998) i=3998;
    float d=z-i*2, sn=sn_[i], cs=cs_[i];
    o->x=cx[i]+sn*d+cs*x; o->y=y; o->z=cz[i]+cs*d-sn*x;
}
static unsigned short __attribute__((aligned(16))) tx_[5][32*32];   /* 16-bit, 2 KB each */
static void textures(void) {                 /* 0 plain 1 brick 2 cobble 3 leaves 4 plaster */
    for (int m=0;m<5;m++) for (int j=0;j<32;j++) for (int i=0;i<32;i++) {
        int x=i*2, y=j*2, n=((x*37+y*91+x*y*7)^(x*13))&31, g=255;
        if (m==1) g=(y%16<2 || (x+((y/16)&1)*16)%32<2) ? 130 : 215+n;
        if (m==2) { int ox=(x+((y/16)&1)*8)%16, oy=y%16; g=(ox<2||oy<2) ? 150 : 250-(ox+oy)*3-n/2; }
        if (m==3) g=(((x+y*3)%12<4)^((x*3-y+64)%16<6)) ? 250-n : 170+n;
        if (m==4) g=228+n-(y%32<2?40:0);
        if (g>255) g=255;                        /* overflow made the black dots */
        tx_[m][j*32+i]=(g>>3)|((g>>2)<<5)|((g>>3)<<11);
    }
    sceKernelDcacheWritebackAll();
}
static void box(float x,float z0,float z1,float hw,float y0,float y1,float th,unsigned c) {
    static const unsigned char f[36]={2,3,7,2,7,6, 0,4,5,0,5,1, 0,2,6,0,6,4, 1,5,7,1,7,3, 0,1,3,0,3,2, 4,6,7,4,7,5};
    float low=y0<y1?y0:y1;
    int vis[6]={ ky>low, ky<low-th, kx<x-hw+1.5f, kx>x+hw-1.5f, z0>kz, 0 };   /* skip hidden faces */
    int i=(int)(z0/2); if (i<0) i=0; if (i>3998) i=3998;
    int sun=(int)sun_[i];
    int light[6]={112,55,80+sun,80-sun,96,74};
    ScePspFVector3 p[8];
    for (int k=0;k<8;k++) {
        float X=x+((k&1)?hw:-hw), Z=(k&4)?z1:z0;
        if (spin) { float dx=X-px, dz=Z-pz; X=px+dx*rc+dz*rs; Z=pz-dx*rs+dz*rc; }
        W(X, ((k&4)?y1:y0)-((k&2)?0:th), Z, &p[k]);
    }
    if (spin) { vis[0]=vis[2]=vis[3]=vis[4]=vis[5]=1; }
    V t[36]; int m=0;
    for (int face=0;face<6;face++) {
        if (!vis[face]) continue;
        unsigned hi=tone(c,light[face]), lo=tone(c,light[face]*3/4);
        for (int n=face*6;n<face*6+6;n++,m++) {
            int k=f[n];
            t[m].u=((face==2||face==3) ? ((k&4)?z1-z0:0) : ((k&1)?hw*2:0))*0.25f;
            t[m].v=(face<2 ? ((k&4)?z1-z0:0) : ((k&2)?0:th))*0.25f;
            t[m].c=(k&2)?hi:lo; t[m].x=p[k].x; t[m].y=p[k].y; t[m].z=p[k].z;
        }
    }
    if (!m) return;
    if (mat!=lastmat) {
        if (!mat) sceGuDisable(GU_TEXTURE_2D);
        else { sceGuEnable(GU_TEXTURE_2D); sceGuTexImage(0,32,32,32,tx_[mat]); sceGuTexFlush(); }
        lastmat=mat;
    }
    V *v=sceGuGetMemory(m*sizeof(V));
    memcpy(v,t,m*sizeof(V));
    sceGumDrawArray(GU_TRIANGLES,GU_TEXTURE_32BITF|GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_3D,m,0,v);
}
static void blk(float x,float y,float z,float w,float h,float d,unsigned c) { box(x,z-d,z+d,w,y+h,y+h,h,c); }
static void cube(float x,float y,float z,float r,unsigned c) { blk(x,y-r,z,r,r*2,r,c); }

/* ---------- game ---------- */
static float px,py,pz,vx,vy,vz,step,camy,ckz;
static int grounded,on,ball,homing,dashed,boost,sparks,taken,kills,hurtT,air,coyote,buf_,ne,ns;
static char dead_[1200];
static float platX(int i,int t) { return pl[i].x+pl[i].mv*sinf(t*0.025f+i); }
static int ground(float x,float z,float from,float *h,int *id) {
    int hit=-1;
    for (int i=0;i<np;i++) {
        Plat *p=&pl[i];
        if (cr[i]>45) continue;
        if (z<p->z0 || z>p->z1 || fabsf(x-platX(i,ticks))>p->hw+0.3f) continue;
        float y=p->y0+(p->y1-p->y0)*(z-p->z0)/(p->z1-p->z0);
        if (y<=from+0.9f && (hit<0 || y>*h)) { *h=y; hit=i; }
    }
    if (id) *id=hit;
    return hit>=0;
}
static void add(float x,float y,float z,int type) { if (nob<1200) { ob[nob]=(Ob){x,y,z,type,0}; nob++; } }
static void load(int n) {
    float z=0,y=0; np=nob=ne=ns=0; len=0;
    for (int i=0;i<lv[n].n;i++) {
        const Ch *c=&lv[n].c[i];
        float gz=z; z+=c->gap;
        Plat *p=&pl[np++];
        *p=(Plat){z,z+c->len,c->x,c->hw,y,y+c->dy,c->mv,c->f&32};
        float m=z+c->len*0.5f, my=y+c->dy*0.5f;
        if (c->f&1024) p->kind=3;
        if (c->f&512) p->kind=2;
        if (c->f&2048) { add(c->x+2,y+c->dy*0.75f,z+c->len*0.75f,9); }
        if (c->f&256) { p->kind=1; p->hw=1.4f;
            add(c->x,y+c->dy*0.3f+0.8f,z+c->len*0.3f,1); add(c->x+5,y+c->dy*0.7f+0.8f,z+c->len*0.7f,1);
            for (int k=6;k<c->len-6;k+=6) add(c->x+(k>c->len/3 && k<c->len*2/3?5:0),y+c->dy*(float)k/c->len+0.9f,z+k,2); }
        if (c->f&16) for (int k=1;k<=2;k++) add(c->x,y+0.8f,gz+c->gap*k/3.0f,1);
        if (c->f&1) for (int k=0;k<2;k++) { float ez=m+k*14; add(c->x+(k?-2:2),y+c->dy*(ez-z)/c->len,ez,1); }
        if (c->f&128) add(c->x,y+c->dy*10.0f/c->len,z+10,8);
        if (c->f&2) add(c->x,y+c->dy*(c->len-5.0f)/c->len,z+c->len-5,3);
        if (c->f&4) add(c->x,y+c->dy*4.0f/c->len,z+4,4);
        if (c->f&8) for (int k=0;k<6;k++) { float sz_=z+6+k*3; add(c->x+((i%3)-1)*2,y+c->dy*(sz_-z)/c->len+0.9f,sz_,2); }
        if (c->f&32) add(c->x,my+1.2f,m,5);
        z+=c->len; y+=c->dy;
    }
    len=z; nm=np;
    for (int i=0;i<nm;i++) if (pl[i].kind==1 && np<127) { pl[np]=pl[i]; pl[np].x+=5; np++; }   /* twin rail */
    for (int i=0;i<nm;i++) if (lv[n].c[i].f&64) {            /* high route reached by a spring */
        Plat b=pl[i]; float side=(i&1)?3.5f:-3.5f;
        add(b.x+side,b.y0+(b.y1-b.y0)*8/(b.z1-b.z0),b.z0+8,3);
        pl[np++]=(Plat){b.z0+18,b.z1-4,b.x+side,2.3f,b.y0+7,b.y1+7,0,0};
        for (float q=b.z0+26;q<b.z1-8;q+=5) add(b.x+side,b.y0+7+(b.y1-b.y0)*(q-b.z0)/(b.z1-b.z0)+0.9f,q,2);
    }
    for (int i=0,alt=0;i<nm-1 && np<124;i++) {
        const Ch *c=&lv[n].c[i];
        if (c->len<80 || lv[n].c[i+1].gap || (c->f&(70|768)) || c->dy>12 || c->dy<-12) continue;
        Plat b=pl[i]; float sl=(b.y1-b.y0)/(b.z1-b.z0);
        if (alt++&1) {                                        /* low wall: roll under, or bounce over */
            float z=b.z0+c->len*0.5f+7, y=b.y0+sl*(z-b.z0);
            add(b.x,y,z,6); add(b.x,y+2.5f,z-13,1); add(b.x,y+4.5f,z-6,1);
            pl[np++]=(Plat){z-3,z+26,b.x,3,y+5.8f,y+5.8f,0,0};
            for (int k=0;k<5;k++) add(b.x,y+6.7f,z+4+k*4,2);
        } else {                                              /* rainbow ring to the high road */
            float z=b.z0+14, hy=b.y0+sl*60+10;
            add(b.x,b.y0+sl*14+3.6f,z,7);
            pl[np++]=(Plat){z+46,b.z1-2,b.x,3,hy,hy,0,0};
            for (float q=z+50;q<b.z1-3;q+=4) add(b.x,hy+0.9f,q,2);
        }
    }
    float h=0,wx=0,wz=0; int i=0; float s=0;
    for (int k=0;k<4000;k++) {                            /* build the curved path */
        while (i<lv[n].n-1 && k*2>=pl[i].z1) i++;
        cx[k]=wx; cz[k]=wz; ch_[k]=h; sn_[k]=sinf(h); cs_[k]=cosf(h); sun_[k]=18*sinf(h+0.9f);
        s=(k*2>=pl[i].z0 && k*2<pl[i].z1) ? lv[n].c[i].curve*0.0174533f*2/lv[n].c[i].len : 0;
        h+=s; wx+=sinf(h)*2; wz+=cosf(h)*2;
    }
    for (int k=0;k<nob;k++) { if (ob[k].type==1 || ob[k].type==9) ne++; if (ob[k].type==2) ns++; }
}
static void respawn(void) {
    pz=ckz; float h=0; int id=0;
    for (id=0;id<nm-1 && pl[id].z1<pz;id++);
    px=platX(id,ticks); ground(px,pz,1000,&h,0); py=camy=h;
    vx=vy=vz=step=0; grounded=1; on=-1; homing=-1; ball=dashed=hurtT=coyote=buf_=sparks=0; air=900; qte=spr=0; face=0; energy=30; memset(cr,0,sizeof cr); memset(shot,0,sizeof shot);
    for (int i=0;i<nob;i++) if (ob[i].type==7) dead_[i]=0;
}
static void start(int n) {
    cur=track=n; rew=1; load(n); ticks=0; ckz=3; taken=kills=0;
    memset(dead_,0,sizeof dead_); respawn();
}
static int wet(void) { for (int i=0;i<np;i++) if (pl[i].water && pz>=pl[i].z0-9 && pz<=pl[i].z1) return py+1<WATER; return 0; }
static int target(void) {                                 /* nearest enemy ahead */
    int t=-1; float best=17*17;
    for (int i=0;i<nob;i++) {
        float fwd=(ob[i].x-px)*sinf(face)+(ob[i].z-pz)*cosf(face);
        float dz=ob[i].z-pz, dx=ob[i].x-px, d=dx*dx+dz*dz;
        if ((ob[i].type==1 || ob[i].type==9) && !dead_[i] && fwd>0.5f && d<best && fabsf(ob[i].y-py)<9) { best=d; t=i; }
    }
    return t;
}
static const unsigned BT[4]={PSP_CTRL_SQUARE,PSP_CTRL_TRIANGLE,PSP_CTRL_CROSS,PSP_CTRL_CIRCLE};
static int hurt(void) {                                  /* returns 1 if that was fatal */
    if (hurtT) return 0;
    if (!sparks) return 1;
    sparks=0; energy=0; hurtT=90; vz=-0.3f; vy=0.2f; grounded=0; beep(130);
    return 0;
}
static int want(int k) { return (qseed+k*k+k*3)&3; }
static int qte_run(unsigned pressed) {
    unsigned hit=pressed&(BT[0]|BT[1]|BT[2]|BT[3]);
    int fail=0;
    if (hit) { if (hit==BT[want(qstep)]) { qstep++; qt=QT; beep(900+qstep*200); } else fail=1; }
    else if (--qt<=0) fail=1;
    qp+=((qstep+1-qt/(float)QT)*0.25f-qp)*0.15f;
    pz=qz+48*qp; px+=(qx-px)*0.1f; py=qy+(qty-qy)*qp+sinf(qp*3.1416f)*4;
    camy+=(py-camy)*0.2f; ball=1; vx=vz=vy=0;
    if (fail) { qte=0; vy=0.1f; vz=0.2f; dashed=1; beep(130); }
    else if (qstep>=4) { qte=0; pz=qz+48; px=qx; py=qty; vz=0.45f; grounded=1; ball=0; }
    return 0;
}
/* 0 playing, 1 fell, 2 cleared */
static int update(SceCtrlData *pad,unsigned pressed) {
    float ax=(pad->Lx-128)/127.0f, ay=(128-pad->Ly)/127.0f, h=0; int id=-1;
    ax=fabsf(ax)<0.2f?0:ax*fabsf(ax)*0.4f+ax*0.6f;        /* soft centre, full edge */
    if (fabsf(ay)<0.3f) ay=0;
    if (pad->Buttons&PSP_CTRL_LEFT) ax=-1;
    if (pad->Buttons&PSP_CTRL_RIGHT) ax=1;
    if (pad->Buttons&PSP_CTRL_UP) ay=1;
    if (pad->Buttons&PSP_CTRL_DOWN) ay=-1;
    ticks++;
    if (qte) return qte_run(pressed);
    int water=wet(), was=boost;
    boost=(pad->Buttons&PSP_CTRL_SQUARE) && energy>0;
    if (boost) { energy-=0.3f; if (energy<0) energy=0; }
    for (int i=0;i<np;i++) if (cr[i]>0) cr[i]++;
    if (boost && !was) beep(300);
    int roll=grounded && (pad->Buttons&PSP_CTRL_CIRCLE);
    for (int i=0;i<nob;i++) if (ob[i].type==6 && grounded && ball && fabsf(pz-ob[i].z)<3.5f && fabsf(py-ob[i].y)<1.5f) roll=1;
    if (pressed&PSP_CTRL_LTRIGGER) step=2.8f;
    if (pressed&PSP_CTRL_RTRIGGER) step=-2.8f;
    float mag=sqrtf(ax*ax+ay*ay), tx=-ax*0.4f, tz=ay*0.5f;       /* free 360 degree running */
    if (mag>1) { tx/=mag; tz/=mag; }
    if (boost) {                                   /* no turning: just slide left and right */
        float dir=cosf(face)<0?-1:1;
        vz+=(dir*2.0f-vz)*0.09f; vx+=(-ax*0.36f-vx)*0.35f; face=dir<0?3.1416f:0; }
    else if (roll) { vx+=tx*0.02f; vz+=tz*0.02f; vx*=0.99f; vz*=0.99f;
        if ((pressed&PSP_CTRL_CIRCLE) && fabsf(vx)+fabsf(vz)<0.55f) { vx=sinf(face)*0.6f; vz=cosf(face)*0.6f; beep(420); } }
    else { float g=mag>0.2f?(grounded?0.16f:0.07f):(grounded?0.16f:0.01f);
        if (vx*vx+vz*vz>0.33f && mag>0.2f && tz>0) g=0.015f;            /* keep built-up speed */ vx+=(tx-vx)*g; vz+=(tz-vz)*g; }
    if (grounded && on>=0 && !water && pl[on].kind!=1) {
        float sl=(pl[on].y1-pl[on].y0)/(pl[on].z1-pl[on].z0);
        if (sl<0) { if (vz>0.2f && vz<1.7f) vz-=sl*0.035f; }          /* downhill builds speed */
        else if (sl>0.45f && !boost) vz-=sl*(vz>0.6f?0.006f:0.11f);    /* steep: need momentum or boost */
        else if (!boost) vz-=sl*0.008f;
    }
    if (water && !boost) { float sp=sqrtf(vx*vx+vz*vz); if (sp>0.25f) { vx*=0.25f/sp; vz*=0.25f/sp; } }
    if (spr && vy>0) { vz=0.42f; vx*=0.9f; }
    if (!boost && vx*vx+vz*vz>0.001f) {
        float d=atan2f(vx,vz)-face; if (d>3.1416f) d-=6.2832f; if (d<-3.1416f) d+=6.2832f;
        face+=d*0.32f; if (face>3.1416f) face-=6.2832f; if (face<-3.1416f) face+=6.2832f; }

    if (grounded) coyote=8; else if (coyote) coyote--;
    if (pressed&PSP_CTRL_CROSS) buf_=8; else if (buf_) buf_--;
    if (buf_ && (coyote || water)) { vy=water?0.24f:0.4f; grounded=coyote=buf_=dashed=0; ball=1; beep(520); }
    else if ((pressed&PSP_CTRL_CROSS) && !grounded && !dashed && homing<0) {
        homing=target(); dashed=1; ball=1; buf_=0; beep(880);
        if (homing<0) { vx+=sinf(face)*0.25f; vz+=cosf(face)*0.25f; if (vy<0.08f) vy=0.08f; }
    }
    if (!(pad->Buttons&PSP_CTRL_CROSS) && vy>0.18f && ball && !dashed && !spr) vy=0.18f;
    if (homing>=0) {
        float dx=ob[homing].x-px, dy=ob[homing].y-py, dz=ob[homing].z-pz, d=sqrtf(dx*dx+dy*dy+dz*dz)+0.01f;
        vx=dx/d*0.9f; vy=dy/d*0.9f; vz=dz/d*0.9f;
    } else if (!grounded) vy-=water?0.008f:(vy<0?0.024f:0.019f);

    if (grounded && on>=0) px+=platX(on,ticks)-platX(on,ticks-1);
    px+=step*0.25f; step*=0.75f;
    for (int k=0;k<4;k++) {
        float old=py;
        px+=vx/4; pz+=vz/4;
        if (pz<1) pz=1;
        int f=ground(px,pz,old,&h,&id);
        if (grounded) {
            if (f && h>old-0.7f) { py=h; vy=(h-old)*4; on=id; } else { grounded=0; on=-1; }
        } else {
            py+=vy/4;
            if (f && vy<=0 && py<=h && old>=h-0.9f) { py=h; vy=0; grounded=1; on=id; ball=dashed=spr=0; homing=-1; }
        }
        for (int i=0;i<nob;i++) {
            Ob *o=&ob[i];
            float dz=fabsf(o->z-pz);
            if (o->type==6) {
                if (dz<3 && fabsf(px-o->x)<9 && py<o->y+5.2f && py>o->y-2 && !(grounded && ball)) { pz=pz<o->z?o->z-3:o->z+3; vz=0; homing=-1; }
                continue;
            }
            if (o->type==7) {
                if (!qte && !dead_[i] && !grounded && dz<2 && fabsf(px-o->x)<2.6f && py>o->y-2 && py<o->y+2) {
                    dead_[i]=1; qte=1; qstep=0; qt=QT; qp=0; qseed=ticks; homing=-1; spr=0;
                    qx=o->x; qy=py; qz=o->z; qty=py; ground(qx,qz+48,1000,&qty,0); beep(1500);
                    return 0;
                }
                continue;
            }
            if (dz>2 || dead_[i] || fabsf(o->x-px)>((o->type==1||o->type==9)?1.5f:1.8f)) continue;
            float dy=py-o->y;
            if ((o->type==1 || o->type==9) && dz<1.6f && fabsf(dy)<1.9f) {
                if (ball||boost) {
                    dead_[i]=1; kills++; beep(200); energy=energy>90?100:energy+10; homing=-1;
                    if (!grounded) { vy=0.34f; vz=0.3f; dashed=0; }
                } else if (!hurtT) {
                    if (!sparks) return 1;
                    sparks=0; energy=0; hurtT=90; vz=-0.3f; vy=0.2f; grounded=0; beep(130);
                }
            } else if (o->type==2 && fabsf(dy)<2) { dead_[i]=1; sparks++; taken++; beep(1320); energy=energy>92?100:energy+8; }
            else if (o->type==3 && dy<1 && dy>-0.5f) { vy=0.68f; vz=0.42f; spr=1; grounded=0; on=-1; ball=1; dashed=0; beep(700); }
            else if (o->type==8 && fabsf(dy)<1) { if (vz>=0 && vz<1.3f) { vz=1.4f; face=0; beep(600); } }
            else if (o->type==4) { dead_[i]=1; ckz=o->z; beep(1000); }
            else if (o->type==5 && fabsf(dy)<4) air=900;
        }
    }
    if (grounded && boost && on>=0) {
        float mid=platX(on,ticks), edge=pl[on].hw-0.4f;
        if (px>mid+edge) { px=mid+edge; vx=0; }
        if (px<mid-edge) { px=mid-edge; vx=0; }
    }
    if (grounded && on>=0 && pl[on].kind==1) {               /* grinding: L and R swap rails */
        if (fabsf(step)>0.1f) { if (pressed&(PSP_CTRL_LTRIGGER|PSP_CTRL_RTRIGGER)) step*=1.8f; }
        else px+=(platX(on,ticks)-px)*0.3f;
        if (vz<0.8f) vz=0.8f;
        vx=0; face=0;
    }
    if (grounded && on>=0 && pl[on].kind==2 && cr[on]==0) { cr[on]=1; beep(180); }
    if (grounded) { if (roll) ball=1; else ball=0; }
    for (int i=0;i<nob;i++) if (ob[i].type==9 && !dead_[i] && (ticks+i*13)%110==0) {
        float dz=ob[i].z-pz;
        if (dz<12 || dz>55) continue;
        for (int k=0;k<8;k++) if (!shot[k].t) {
            float dx=px-ob[i].x, dy=py-ob[i].y-0.6f, d=sqrtf(dx*dx+dy*dy+dz*dz)/0.45f;
            shot[k].x=ob[i].x; shot[k].y=ob[i].y+1.3f; shot[k].z=ob[i].z;
            shot[k].vx=dx/d; shot[k].vy=dy/d; shot[k].vz=-dz/d; shot[k].t=150; beep(240); break;
        }
    }
    for (int k=0;k<8;k++) if (shot[k].t) {
        shot[k].t--; shot[k].x+=shot[k].vx; shot[k].y+=shot[k].vy; shot[k].z+=shot[k].vz;
        if (fabsf(shot[k].x-px)<0.9f && fabsf(shot[k].z-pz)<1.0f && fabsf(shot[k].y-py-0.8f)<1.2f) {
            shot[k].t=0;
            if (ball||boost) beep(600); else if (hurt()) return 1;
        }
    }
    for (int i=0;i<nm;i++) if (pz>=pl[i].z0 && pz<=pl[i].z1) {
        if (pl[i].kind==3) {                               /* walled ground: no falling off */
            float e=pl[i].hw-0.5f;
            if (px>pl[i].x+e) { px=pl[i].x+e; vx=0; }
            if (px<pl[i].x-e) { px=pl[i].x-e; vx=0; }
        }
        if (i+1<nm && pl[i+1].kind==1 && pz>pl[i].z1-35) px+=(pl[i+1].x-px)*0.1f;   /* line up with the rail */
        break;
    }
    if (hurtT) hurtT--;
    if (wet()) { if (--air<=0) return 1; if (air<=300 && air%60==0) beep(air<=120?1100:800); } else air=900;
    camy+=(py-camy)*0.15f;
    int i=0; while (i<nm-1 && pl[i].z1<pz) i++;
    if (py<(pl[i].y0<pl[i].y1?pl[i].y0:pl[i].y1)-14) return 1;
    return pz>len-6?2:0;
}
#define RW 360                      /* 3D is drawn small, then stretched */
#define RH 204
#define OFF 0xCC000
typedef struct { float u,v,x,y,z; } U;
static void upscale(void *fb) {
    sceGuDrawBufferList(GU_PSM_5650,fb,512); sceGuScissor(0,0,480,272);
    sceGuOffset(2048-240,2048-136); sceGuViewport(2048,2048,480,272);
    sceGuDisable(GU_DEPTH_TEST); sceGuDisable(GU_FOG); sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_5650,0,0,0); sceGuTexImage(0,512,256,512,(void*)(0x04000000+OFF)); sceGuTexFlush();
    sceGuTexFunc(GU_TFX_REPLACE,GU_TCC_RGB); sceGuTexFilter(GU_LINEAR,GU_LINEAR);
    for (int x=0;x<RW;x+=36) {                                  /* thin strips are faster */
        U *v=sceGuGetMemory(2*sizeof(U));
        v[0]=(U){x,0,x*480.0f/RW,0,0}; v[1]=(U){x+36,RH,(x+36)*480.0f/RW,272,0};
        sceGuDrawArray(GU_SPRITES,GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_2D,2,0,v);
    }
    sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGBA); sceGuTexFilter(GU_NEAREST,GU_NEAREST);
    sceGuEnable(GU_DEPTH_TEST);
}
static void quad(float x0,float y0,float x1,float y1,unsigned top,unsigned bot) {
    x0*=RW/480.0f; x1*=RW/480.0f; y0*=RH/272.0f; y1*=RH/272.0f;
    S *v=sceGuGetMemory(4*sizeof(S));
    v[0]=(S){top,x0,y0,0}; v[1]=(S){top,x1,y0,0}; v[2]=(S){bot,x0,y1,0}; v[3]=(S){bot,x1,y1,0};
    sceGuDrawArray(GU_TRIANGLE_STRIP,GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_2D,4,0,v);
}
static void quad_full(float x0,float y0,float x1,float y1,unsigned c) {
    S *v=sceGuGetMemory(4*sizeof(S));
    v[0]=(S){c,x0,y0,0}; v[1]=(S){c,x1,y0,0}; v[2]=(S){c,x0,y1,0}; v[3]=(S){c,x1,y1,0};
    sceGuDrawArray(GU_TRIANGLE_STRIP,GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_2D,4,0,v);
}
static void sky(void) {
    sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_DEPTH_TEST);
    quad(0,0,480,170,0xffe07020,0xffffe0a8); quad(0,170,480,272,0xffffe0a8,0xffffe8c0);
    int i=(int)(pz/2); if (i>3998) i=3998;
    for (int c=0;c<7;c++) {
        float x=fmodf(c*117+ch_[i]*300+ticks*0.05f+7000,700)-100, y=18+(c*47)%90, w=30+(c*13)%35;
        quad(x,y,x+w*2,y+12,0xfffff4ee,0xfff8e8d8); quad(x+w*0.4f,y-9,x+w*1.4f,y+2,0xffffffff,0xfffff4ee);
    }
    quad(430,18,452,40,0xffa0ffff,0xff40d8ff);
    sceGuEnable(GU_DEPTH_TEST); sceGuEnable(GU_TEXTURE_2D);
}
static void tree(float x,float y,float z,int n) {
    mat=1; blk(x,y-30,z,0.5f,36+(n%3),0.5f,0xff285880);
    mat=3; y+=6+(n%3);
    blk(x,y-1,z,3.4f,1,1.2f,0xff20a040); blk(x,y-1,z,1.2f,1,3.4f,0xff20a040); blk(x,y,z,2,1.3f,2,0xff38c858);
}
static void palm(float x,float y,float z,int n) {
    mat=1; blk(x,y,z,0.35f,3,0.35f,0xff407098); blk(x+0.3f,y+3,z,0.3f,3,0.3f,0xff407098);
    mat=3; float t=y+6+(n&1);
    blk(x+0.5f,t,z,3,0.3f,0.7f,0xff30a038); blk(x+0.5f,t+0.1f,z,0.7f,0.3f,3,0xff38b840);
    mat=0; cube(x+0.8f,t-0.3f,z,0.35f,0xff305080);
}
static void beach(int fr,int n,float z,float y) {          /* sea, islands, cliffs, falls, arches */
    mat=0; blk(0,-18,z+5,70,1,5.6f,(n&1)?0xffc8b020:0xffd0bc28);
    blk(((n*29)%50)-25,-16.9f,z+3+sinf(fr*0.05f+n)*2,3,0.05f,0.4f,0xfffff0e0);       /* foam */
    for (int q=-1;q<=1;q+=2) {
        int k=n*3+q+1; float x=q*(17+k%7);
        if (k%4==0) { mat=4; blk(x,-18,z,6,3,5,0xff90d8f8); palm(x-2,-15,z,k); palm(x+3,-15,z+2,k+1);
            mat=3; blk(x+1,-15,z-2,2,1.2f,2,0xff38b048); }
        else if (k%4==2) { mat=2; blk(x+q*8,-18,z,5,y+22,5.6f,0xff607890); mat=3; blk(x+q*8,y+4,z,5.3f,2,5.8f,0xff38a840); palm(x+q*6,y+6,z,k); }
        else if (k%7==1) { mat=2; blk(x,-18,z,2,4,2,0xff708088); }
    }
    if (n%24==14) { mat=2; blk(40,-18,z,16,44,6,0xff607078); mat=3; blk(40,26,z,11,8,5,0xff309038); blk(40,34,z,6,6,4,0xff38a040);
        mat=0; blk(36,-17,z-6.2f,3,43,0.2f,0xffffead0);
        for (int k=0;k<6;k++) blk(35+(k*7)%3,26-((fr+k*9)%54)*0.8f,z-6.5f,0.4f,2,0.1f,0xffffffff);
        blk(36,-17,z-7,6,2,1,0xfffff8f0); }
    if (n%19==7) { mat=2; for (int q=-1;q<=1;q+=2) blk(q*11,-18,z,1.6f,y+30,1.6f,0xff6890a8);
        blk(0,y+10,z,12.6f,2.4f,1.6f,0xff6890a8); mat=3; blk(0,y+12.4f,z,12,0.8f,1.8f,0xff38a840); }
}
static void scenery(int fr,float lo,float hi) {
    for (int n=(int)lo/11;n<(int)hi/11;n++) {
        float z=n*11; int i=0;
        if (z<0 || z>len) continue;
        while (i<nm-1 && pl[i].z1<z) i++;
        float y=pl[i].y0; int temple=cur==1 && i>=9;
        if (cur==2) { beach(fr,n,z,y); continue; }
        mat=3; blk(0,y-34,z+5,60,1,6,!cur?0xffd09840:0xff30803c);
        for (int q=-1;q<=1;q+=2) {
            float x=q*(15+(n%3));
            if (!cur) {
                float t=2+(n*7+q+9)%5;
                mat=4; blk(x,y-34,z,3,34+t,3.5f,0xfff4f8fc); blk(x,y+t,z,3.2f,0.4f,3.7f,0xffd8e0e8);
                mat=0; blk(x-q*3.05f,y-1,z,0.1f,2.2f,0.8f,0xffb06828);
                for (int w=-1;w<=1;w+=2) { blk(x-q*3.05f,y+t-2,z+w*2,0.1f,1,0.5f,0xff905838); blk(x-q*3.1f,y+t-2.2f,z+w*2,0.1f,0.2f,0.8f,0xff3040d0); }
                if (n&1) { mat=4; blk(x,y+t+0.4f,z,2,1,2,0xffe08030); blk(x,y+t+1.4f,z,1.2f,0.7f,1.2f,0xfff09840); }
                else if (n%8==2) { mat=4; blk(x,y+t,z,1,6,1,0xfff0f0f0); mat=0;
                    for (int b=0;b<4;b++) { float a=fr*0.03f+b*1.57f;
                        for (int r=1;r<4;r++) cube(x+cosf(a)*r*1.2f,y+t+6+sinf(a)*r*1.2f,z-1.3f,0.3f,0xff306898); } }
                mat=3; if (n%3==0) blk(x-q*5,y-1,z+4,0.8f,1.6f,0.8f,0xff38a848);
                if (n%4==1) { mat=0; cube(x-q*4,y,z-3,0.4f,0xff8040f0); }
            } else if (!temple) {
                tree(x,y,z,n+q); tree(x+q*9,y,z+5,n);
                mat=3; blk(x-q*5,y-2,z+4,1.6f,2,1.6f,0xff20b060); blk(x-q*6,y-2,z+8,1,1.2f,1,0xff40d078);
                if (n%12==5) { mat=1; for (int k=0;k<5;k++) blk(x+q*6,y-4+k*4,z,8-k*1.4f,4,8-k*1.4f,0xff80b0c0); }
            } else {
                float wx=q*13;
                mat=1; blk(wx+q*2,y-20,z,1,36,5.6f,0xff78a8b8); blk(wx,y+4,z,1.2f,0.6f,5.6f,0xff509880);
                if (n&1) { blk(wx,y-20,z,0.9f,34,0.9f,0xff90c0d0); blk(wx,y+13,z,1.7f,1,1.7f,0xff60a8c8);
                    mat=0; blk(wx-q*1.2f,y+4.6f,z,0.3f,0.8f,0.3f,0xff305878); cube(wx-q*1.2f,y+6+sinf(fr*0.3f+n)*0.15f,z,0.4f,0xff20b0ff); }
                else { blk(wx,y+0.6f,z,1.1f,2.2f,1.1f,0xff709080); blk(wx,y+2.8f,z,0.7f,1.2f,0.7f,0xff80a090);
                    mat=0; blk(wx-q*0.75f,y+3.4f,z,0.05f,0.2f,0.45f,0xff20e0ff); }
                mat=3; if (n%3==0) blk(wx+q*0.8f,y+8,z+3,0.15f,7,0.5f,0xff30a050);
            }
        }
        if (temple && n%3==0) { mat=1; blk(0,y+15,z,16,1.5f,2,0xff6890a0); blk(-9,y+13,z,2,2,1.6f,0xff5880a0); blk(9,y+13,z,2,2,1.6f,0xff5880a0); }
    }
    if (cur==1 && pl[9].z0>lo-10 && pl[9].z0<hi) {             /* temple gate */
        float z=pl[9].z0, y=pl[9].y0; mat=1;
        for (int q=-1;q<=1;q+=2) { blk(q*12,y-20,z,3,34,3,0xff80b8c8); blk(q*8.5f,y-20,z,1,30,2,0xff5890a8); }
        for (int k=0;k<4;k++) blk(0,y+11+k*2.5f,z,15-k*3.5f,2.5f,3,k&1?0xff70a8b8:0xff90c8d8);
        mat=0; blk(0,y+12,z-3.1f,1.5f,1.5f,0.1f,0xff20d0ff);
    }
}
static float runph; static int idle;
static void hero(int fr) {
    mat=0; spin=1; rc=cosf(face); rs=sinf(face);
    if (ball) {
        float a=fr*0.6f;
        blk(px,py+0.25f,pz,0.5f,0.9f,0.5f,0xffd0c020); blk(px,py+0.1f,pz,0.35f,1.2f,0.35f,0xffe0d840);
        cube(px,py+0.7f+sinf(a)*0.55f,pz+cosf(a)*0.55f,0.22f,0xff3018d0);
        spin=0; return;
    }
    float sp=sqrtf(vx*vx+vz*vz); runph+=sp*0.9f>0.55f?0.55f:sp*0.9f;
    idle=sp<0.04f?idle+1:0;
    float run=sp<0.04f?0:1, k=sinf(runph)*0.6f*run;
    float b=run?fabsf(cosf(runph))*0.14f:sinf(fr*0.05f)*0.05f, lean=sp*0.35f>0.4f?0.4f:sp*0.35f;
    float tap=(idle>150 && (fr/12&1))?0.18f:0, look=idle>60?sinf(fr*0.025f)*0.12f:0;
    for (int q=-1;q<=1;q+=2) {
        float lz=pz+q*k, lift=run*(q*cosf(runph)>0?fabsf(cosf(runph))*0.35f:0)+(q>0?tap:0);
        blk(px+q*0.24f,py+0.25f+lift,pz+q*k*0.5f,0.13f,0.5f,0.14f,0xff484048);
        blk(px+q*0.24f,py+lift,lz+0.1f,0.18f,0.26f,0.34f,0xffffffff);
        blk(px+q*0.24f,py+0.09f+lift,lz+0.1f,0.19f,0.07f,0.35f,0xff3018d0);
        float az=boost?-0.7f:-q*k*0.8f, ay=py+0.8f+b+(boost?0.15f:sp*0.3f*fabsf(k));
        blk(px+q*0.56f,ay,pz+az*0.5f,0.11f,0.5f,0.12f,0xffd0c020); cube(px+q*0.56f,ay-0.05f,pz+az,0.16f,0xffffffff);
    }
    blk(px,py+0.7f+b,pz+lean*0.4f,0.38f,0.7f,0.27f,0xffd0c020);
    blk(px,py+1.3f+b,pz-0.35f-sp,0.2f,0.13f,0.2f+sp*0.6f,0xff30e0ff);              /* scarf */
    float hx=px+look, hz=pz+lean, hy=py+1.42f+b;
    blk(hx,hy,hz,0.36f,0.6f,0.33f,0xff90c0f8);                                     /* face */
    blk(hx-0.15f,hy+0.22f,hz+0.33f,0.07f,0.15f,0.03f,0xff402010); blk(hx+0.15f,hy+0.22f,hz+0.33f,0.07f,0.15f,0.03f,0xff402010);
    blk(hx,hy+0.45f,hz-0.04f,0.42f,0.26f,0.38f,0xff3018d0);                        /* crimson spikes */
    for (int q=-1;q<=1;q++) {
        float t=hy+0.68f+(q==0?0.1f:0);
        blk(hx+q*0.26f,t,hz-0.08f-sp*0.2f,0.11f,0.3f,0.13f,0xff3820e0);
        blk(hx+q*0.32f,t+0.26f,hz-0.2f-sp*0.4f,0.06f,0.22f,0.07f,0xff6050ff);
        blk(hx+q*0.24f,hy+0.3f,hz-0.45f-sp*0.3f,0.09f,0.22f,0.16f,0xff3018d0);
    }
    spin=0;
}
static void icon(int b,float x,float y,float r,unsigned c) {      /* PSP button symbols */
    static const unsigned col[4]={0xffd080ff,0xff60e060,0xffffa050,0xff4040ff};
    if (!c) c=col[b];
    for (float d=0;d<4;d++) {
        float q=r-d; int n=b==3?17:b==1?4:b==0?5:2;
        for (int part=0;part<(b==2?2:1);part++) {
            S *v=sceGuGetMemory(n*sizeof(S));
            for (int i=0;i<n;i++) {
                float dx,dy;
                if (b==0) { dx=((i+1)&2)?q:-q; dy=(i&2)?q:-q; }
                else if (b==1) { int k=i%3; dx=k==0?0:k==1?q:-q; dy=k==0?-q:q*0.75f; }
                else if (b==2) { dx=(i?q:-q)+d*1.5f; dy=(i^part)?q:-q; }
                else { float a=i*0.3927f; dx=cosf(a)*q; dy=sinf(a)*q; }
                v[i]=(S){c,x+dx,y+dy,0};
            }
            sceGuDrawArray(GU_LINE_STRIP,GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_2D,n,0,v);
        }
    }
}
static void digit(int d,float x,float y,unsigned c) {
    static const unsigned char seg[10]={63,6,91,79,102,109,125,7,127,111};
    static const float r[7][4]={{0,0,24,6},{18,0,24,24},{18,20,24,44},{0,38,24,44},{0,20,6,44},{0,0,6,24},{0,19,24,25}};
    for (int k=0;k<7;k++) if (seg[d]&(1<<k)) quad_full(x+r[k][0],y+r[k][1],x+r[k][2],y+r[k][3],c);
}
static void water_ui(int fr) {
    sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_DEPTH_TEST);
    sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
    quad_full(0,0,480,272,0x48a05808);                                     /* blue tint */
    for (int k=0;k<6;k++) { float x=k*95+sinf(fr*0.03f+k)*30; quad_full(x,0,x+14,120+(k&1)*50,0x18ffffc0); }
    for (int k=0;k<16;k++) {                                               /* bubbles */
        float y=280-(fr*(1+k%3)+k*53)%300, x=(k*97)%480+sinf(fr*0.08f+k)*6, r=2+k%3;
        quad_full(x,y,x+r,y+r,0x90fff0e0);
    }
    if (air<600) quad_full(0,0,480,272,(air/30&1)?0x20000000:0x00000000);
    quad_full(140,250,340,258,0xc0201008); quad_full(140,250,140+air*200.0f/900,258,air<300?0xff3040ff:0xffffd040);
    if (air<300) digit(air/60+1>5?5:air/60+1,228,60,(air%60>30)?0xff3040ff:0xffffffff);
    sceGuDisable(GU_BLEND); sceGuEnable(GU_DEPTH_TEST);
}
static void gauge(int fr) {
    sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_DEPTH_TEST);
    quad_full(12,240,178,262,0xff201008); quad_full(15,243,175,259,0xff503828);
    unsigned c=boost?((fr&4)?0xffffffff:0xffffd040):energy>=99?0xff30e8ff:0xffff9020;
    quad_full(15,243,15+energy*1.6f,259,c);
    for (int k=1;k<10;k++) quad_full(15+k*16,243,16+k*16,259,0xff201008);
    sceGuEnable(GU_DEPTH_TEST);
}
static void qte_ui(void) {
    sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_DEPTH_TEST);
    quad_full(130,40,350,150,0xff201008);
    icon(want(qstep),240,88,30,0);
    for (int k=0;k<4;k++) icon(want(k),195+k*30,134,9,k<qstep?0xff808080:0);
    quad_full(140,156,140+200.0f*qt/QT,164,0xff30e8ff);
    sceGuEnable(GU_DEPTH_TEST);
}
static void draw(int fr) {
    float lo=pz-9, hi=pz+80;
    lastmat=-1;
    for (int i=0;i<np;i++) {
        Plat *p=&pl[i];
        float s=(p->y1-p->y0)/(p->z1-p->z0), x=platX(i,ticks);
        int temple=cur==1 && p->z0>=pl[9].z0;
        if (p->kind==1) { mat=0;
            for (float z=p->z0;z<p->z1;z+=5) { float e=z+5<p->z1?z+5:p->z1; if (e<lo || z>hi) continue;
                float a=p->y0+s*(z-p->z0), b=p->y0+s*(e-p->z0);
                box(x,z,e,0.25f,a,b,0.3f,0xffe8e0d8); box(x,z,z+0.4f,0.15f,a-0.3f,a-0.3f,5,0xff807068); }
            continue; }
        if (p->kind==3) {
            for (float z=p->z0;z<p->z1;z+=6) { float e=z+6<p->z1?z+6:p->z1; if (e<lo || z>hi) continue;
                float a=p->y0+s*(z-p->z0), b=p->y0+s*(e-p->z0); int odd=(int)(z/6)&1;
                mat=cur==2?4:temple?1:2;
                box(x,z,e,p->hw,a,b,0.6f,cur==2?(odd?0xff90d0f0:0xff98d8f8):!cur?(odd?0xff98c0d8:0xffb0d8f0):temple?0xff90b8c0:(odd?0xff407898:0xff4888a8));
                if (s>0.45f) { mat=0; box(x,z,z+0.8f,p->hw-1,a+0.05f,a+0.6f,0.1f,0xff20e8ff); }
                mat=cur==2?2:temple?1:3;
                box(x,z,e,p->hw,a-0.6f,b-0.6f,cur==2?7:24,cur==2?0xff5898c8:!cur?0xff6890a8:0xff386850);
                box(x+p->hw+0.6f,z,e,0.6f,a+(cur==2?6:2.5f),b+(cur==2?6:2.5f),cur==2?8:3.2f,cur==2?0xff608098:!cur?0xfff0f4f8:temple?0xff78a0b0:0xff407060);
                if (cur==2) { mat=0; box(x-p->hw-24,z,e,24,a-0.5f,b-0.5f,0.3f,odd?0xffc8b828:0xffd8c830);
                    float w=sinf(fr*0.06f+z*0.3f)*0.6f; box(x-p->hw-0.6f-w,z,e,0.5f,a-0.4f,b-0.4f,0.1f,0xfffffff0); }
                else box(x-p->hw-0.6f,z,e,0.6f,a+1.6f,b+1.6f,2.3f,!cur?(odd?0xffe0e8f0:0xffd08838):temple?0xff78a0b0:0xff407060);
            }
            continue; }
        float sink=cr[i]>45?(cr[i]-45)*0.35f:0, shake=(cr[i]>0 && cr[i]<=45)?(((int)cr[i]&2)?0.15f:-0.15f):0;
        if (sink>30) continue;
        x+=shake;
        if (p->kind==2) { if (p->z1>lo && p->z0<hi) { mat=2; box(x,p->z0,p->z1,p->hw,p->y0-sink,p->y1-sink,1.2f,0xff40a0e8); } continue; }
        for (float z=p->z0;z<p->z1;z+=5) {
            float e=z+5<p->z1?z+5:p->z1;
            if (e<lo || z>hi) continue;
            float a=p->y0+s*(z-p->z0), b=p->y0+s*(e-p->z0);
            int odd=(int)(z/5)&1;
            mat=temple?1:2;
            if (cur==2) { mat=1; box(x,z,e,p->hw,a,b,0.5f,p->mv!=0?0xff40b0f0:(odd?0xff508ccc:0xff5c9cdc));
                mat=4; box(x,z,e,p->hw-1.2f,a-0.5f,b-0.5f,(p->mv!=0||i>=nm)?0.6f:2.5f,0xff90d0f0); mat=1;
                for (int q=-1;q<=1;q+=2) { box(x+q*(p->hw-0.2f),z,z+0.6f,0.2f,a+1.1f,a+1.1f,1.6f,0xff305880); box(x+q*(p->hw-0.2f),z,e,0.08f,a+0.9f,b+0.9f,0.15f,0xff90c8e0); }
                continue; }
            box(x,z,e,p->hw,a,b,0.5f,p->mv!=0?0xff40b0f0 : !cur?(odd?0xff98c0d8:0xffb0d8f0) : temple?0xff90b8c0:(odd?0xff5088b0:0xff5890b8));
            mat=1; box(x,z,e,p->hw-0.3f,a-0.5f,b-0.5f,(p->mv!=0||i>=nm)?0.8f:5,!cur?0xff6890a8:0xff488068);
            mat=!cur?4:temple?1:3;
            for (int q=-1;q<=1;q+=2)
                box(x+q*(p->hw-0.25f),z,e,0.25f,a+0.3f,b+0.3f,0.3f,!cur?(odd?0xffe08838:0xffffffff):temple?0xff50a8c8:0xff30b048);
        }
    }
    scenery(fr,lo,hi);
    mat=0;
    int lock=(!grounded && !dashed)?target():-1;
    for (int i=0;i<nob;i++) {
        Ob *o=&ob[i];
        if (o->z<lo || o->z>hi || (dead_[i] && o->type!=4)) continue;
        float x=o->x,y=o->y,z=o->z;
        if (o->type==1) {
            float b=sinf(fr*0.1f+i)*0.2f, sp=sinf(fr*0.5f)*0.5f;
            blk(x,y+0.3f+b,z,0.7f,0.9f,0.7f,0xff902878); blk(x,y+1.2f+b,z,0.45f,0.3f,0.45f,0xffb048a0);
            cube(x,y+0.8f+b,z-0.75f,0.25f,0xff2040ff); cube(x,y+1.75f+b,z,0.15f,0xff20e0ff);
            for (int q=-1;q<=1;q+=2) blk(x+q*1.1f,y+0.8f+b,z,0.45f,0.12f,0.2f+sp*q*0.2f,0xff606060);
            if (i==lock) { cube(x,y+2.7f,z,0.3f,0xff00ff40); cube(x,y+3.3f,z,0.18f,0xff00ff40); }
        } else if (o->type==9) {
            blk(x,y,z,0.9f,0.5f,0.9f,0xff404048); blk(x,y+0.5f,z,0.75f,1.2f,0.6f,0xff3040c8);
            blk(x,y+1.7f,z,0.45f,0.5f,0.45f,0xffb0b8c0); blk(x,y+1.85f,z-0.47f,0.3f,0.14f,0.04f,0xff20f0ff);
            blk(x,y+1,z-1,0.22f,0.3f,0.6f,0xff303030); cube(x,y+1.15f,z-1.7f,((ticks+i*13)%110>85)?0.3f:0.14f,0xff2080ff);
            if (i==lock) cube(x,y+3,z,0.3f,0xff00ff40); }
        else if (o->type==2) { float w=fabsf(sinf(fr*0.08f+i))*0.25f+0.08f; blk(x,y-0.3f,z,w,0.6f,0.12f,0xff30e8ff); }
        else if (o->type==3) { blk(x,y,z,1.5f,0.3f,1.2f,0xff505050); blk(x,y+0.3f,z,1.2f,0.3f,1,0xff2030e0); }
        else if (o->type==8) { mat=0; blk(x,y,z,2,0.1f,2,0xff505050); for (int k=-1;k<=1;k++) blk(x,y+0.1f,z+k*1.2f,1.5f-k*0.4f,0.06f,0.3f,0xff20e8ff); }
        else if (o->type==4) { blk(x+4,y,z,0.15f,3,0.15f,0xffd0d0d0); cube(x+4,y+3.3f,z,0.5f,dead_[i]?0xff30e040:0xff3040e0); }
        else if (o->type==6) { mat=1; box(x,z-3,z+3,9,y+5.5f,y+5.5f,4.2f,0xff7090a8); mat=0;
            for (int k=-4;k<=4;k++) blk(x+k*2,y+1.3f,z-3.05f,0.5f,0.5f,0.05f,0xff20e0ff); }
        else if (o->type==7) { static const unsigned rb[6]={0xff3030ff,0xff20a0ff,0xff20f0ff,0xff40e040,0xffffa020,0xffff40c0};
            for (int k=0;k<12;k++) { float a=k*0.5236f+fr*0.04f; cube(x+cosf(a)*2.2f,y+sinf(a)*2.2f,z,0.36f,rb[k%6]); } }
        else cube(x,y+sinf(fr*0.1f)*0.4f,z,0.6f,0xfffff0d0);
    }
    for (int k=0;k<8;k++) if (shot[k].t) cube(shot[k].x,shot[k].y,shot[k].z,0.3f,(fr&2)?0xff20c0ff:0xff3040ff);
    float h;
    if (ground(px,pz,py,&h,0)) blk(px,h+0.02f,pz,0.55f,0.03f,0.55f,0xff303030);
    blk(0,pl[nm-1].y0+5,len-4,3,1,0.4f,0xff00d0ff);
    for (int q=-3;q<=3;q+=6) blk(q,pl[nm-1].y0,len-4,0.3f,5,0.3f,0xfff0f0f0);
    if (boost) for (int i=1;i<5;i++) blk(px-vx*i*2,py+0.5f,pz-i*1.4f,0.45f-i*0.08f,0.9f-i*0.15f,0.5f,0xffffe060);
    sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0); sceGuDepthMask(1);
    for (int i=0;i<nm;i++) if (pl[i].water)
        for (float z=pl[i].z0-9;z<pl[i].z1;z+=8)
            if (z>lo && z<hi && pl[i].y0<WATER) box(0,z,z+8<pl[i].z1?z+8:pl[i].z1,11,WATER,WATER,0.02f,0x60e0a030);
    sceGuDepthMask(0); sceGuDisable(GU_BLEND);
    if (!(hurtT&4)) hero(fr);
}

/* ---------- HOME button support ---------- */
static int running = 1;
static int exitCb(int a, int b, void *c) { running = 0; return 0; }
static int cbThread(SceSize n, void *a) {
    sceKernelRegisterExitCallback(sceKernelCreateCallback("exit", exitCb, NULL));
    sceKernelSleepThreadCB();
    return 0;
}

int main(void) {
    int t = sceKernelCreateThread("cb", cbThread, 0x11, 0x1000, 0, NULL);
    if (t >= 0) sceKernelStartThread(t, 0, NULL);

    pspDebugScreenInitEx(NULL, PSP_DISPLAY_PIXEL_FORMAT_565, 0);
    pspDebugScreenEnableBackColor(0);
    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_5650, (void*)0, 512);
    sceGuDispBuffer(480, 272, (void*)0x44000, 512);
    sceGuDepthBuffer((void*)0x88000, 512);
    sceGuOffset(2048-240, 2048-136);
    sceGuViewport(2048, 2048, 480, 272);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, 480, 272);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_CLIP_PLANES);
    sceGuFinish(); sceGuSync(0, 0);
    sceGuDisplay(GU_TRUE);

    wav[0]=sceIoOpen("disc0:/PSP_GAME/USRDIR/SPARK1.WAV",PSP_O_RDONLY,0);
    if (wav[0]<0) wav[0]=sceIoOpen("ms0:/PSP/MUSIC/SPARK1.WAV",PSP_O_RDONLY,0);
    wav[1]=sceIoOpen("disc0:/PSP_GAME/USRDIR/SPARK2.WAV",PSP_O_RDONLY,0);
    if (wav[1]<0) wav[1]=sceIoOpen("ms0:/PSP/MUSIC/SPARK2.WAV",PSP_O_RDONLY,0);
    wav[2]=sceIoOpen("disc0:/PSP_GAME/USRDIR/SPARK3.WAV",PSP_O_RDONLY,0);
    if (wav[2]<0) wav[2]=sceIoOpen("ms0:/PSP/MUSIC/SPARK3.WAV",PSP_O_RDONLY,0);
    scePowerSetClockFrequency(333,333,166);      /* full CPU speed */
    textures();
    sceGuStart(GU_DIRECT,list);
    sceGuTexMode(GU_PSM_5650,0,0,0); sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGBA);
    sceGuTexWrap(GU_REPEAT,GU_REPEAT); sceGuTexFilter(GU_NEAREST,GU_NEAREST); sceGuEnable(GU_TEXTURE_2D);
    sceGuFinish(); sceGuSync(0,0);
    pspAudioInit();
    pspAudioSetChannelCallback(0, audio, NULL);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    void *fb=(void*)0;
    int mode=1,sel=0,fr=0,best[NL]={0},rank=0,msg=0,deaths=0;
    unsigned old=0; const char *R="-EDCBAS";
    start(0);
    unsigned last=sceDisplayGetVcount();
    while (running) {
        unsigned now=sceDisplayGetVcount(); int steps=now-last; last=now;
        if (steps<1) steps=1;
        if (steps>4) steps=4;
        SceCtrlData pad; sceCtrlReadBufferPositive(&pad,1);
        unsigned pressed=pad.Buttons&~old; old=pad.Buttons; fr++;
        if (mode==1) {
            if (pressed&PSP_CTRL_UP) sel=(sel+NL-1)%NL;
            if (pressed&PSP_CTRL_DOWN) sel=(sel+1)%NL;
            if (pressed&(PSP_CTRL_CROSS|PSP_CTRL_START)) { start(sel); deaths=0; mode=0; }
        } else if (mode==2) { if (pressed&(PSP_CTRL_CROSS|PSP_CTRL_START)) mode=1; }
        else if (pressed&PSP_CTRL_START) mode=1;
        else {
            int r=0;
            for (int k=0;k<steps && !r;k++) r=update(&pad,k?0:pressed);
            if (r==1) { respawn(); deaths++; msg=60; }
            if (r==2) {
                float par=len/22, t=(2*par-ticks/60.0f)/par;
                t=t<0?0:t>1?1:t;
                float sc=40.0f*kills/ne+30.0f*taken/ns+30*t-deaths*3;
                rank=sc>=85?6:sc>=70?5:sc>=55?4:sc>=40?3:sc>=25?2:1;
                if (rank>best[cur]) best[cur]=rank;
                mode=2;
            }
        }
        sceGuStart(GU_DIRECT,list);
        sceGuDrawBufferList(GU_PSM_5650,mode?fb:(void*)OFF,512);
        sceGuScissor(0,0,mode?480:RW,mode?272:RH);
        sceGuOffset(2048-(mode?240:RW/2),2048-(mode?136:RH/2));
        sceGuViewport(2048,2048,mode?480:RW,mode?272:RH);
        sceGuClearColor(mode?0xff301808 : wet()?0xff804008 : !cur?0xffffc890:0xff60a0d0);
        sceGuClearDepth(0);
        sceGuClear(GU_COLOR_BUFFER_BIT|GU_DEPTH_BUFFER_BIT);
        if (!mode) {
            if (!wet()) sky();
            lastmat=-1; kx=px*0.85f; ky=camy+4.6f; kz=pz-8;
            sceGuEnable(GU_FOG); sceGuFog(wet()?8:50,wet()?55:88,wet()?0xff804008:0xffffe8c0);
            sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
            sceGumPerspective(boost?78:65,16.0f/9.0f,0.5f,220);
            sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
            ScePspFVector3 eye,at,up={0,1,0};
            W(px*0.85f,camy+4.6f,pz-8,&eye); W(px,camy+1.2f,pz+6,&at);
            sceGumLookAt(&eye,&at,&up);
            sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
            draw(fr);
            upscale(fb);
            if (wet()) water_ui(fr);
            if (qte) qte_ui();
            gauge(fr);
        }
        sceGuFinish(); sceGuSync(0,0);
        pspDebugScreenSetOffset((int)fb);
        #define AT(x,y) pspDebugScreenSetXY(x,y)
        if (mode==1) {
            AT(27,8); pspDebugScreenPrintf("SPARK RUNNER");
            for (int i=0;i<NL;i++) { AT(20,13+i*2);
                pspDebugScreenPrintf("%c %-18s best %c",sel==i?'>':' ',lv[i].name,R[best[i]]); }
            AT(3,26); pspDebugScreenPrintf("X jump/homing  O roll  SQUARE boost  L R sidestep");
        } else if (mode==2) {
            AT(26,10); pspDebugScreenPrintf("RANK  %c",R[rank]);
            AT(22,14); pspDebugScreenPrintf("Time    %d s",ticks/60);
            AT(22,16); pspDebugScreenPrintf("Enemies %d/%d",kills,ne);
            AT(22,18); pspDebugScreenPrintf("Sparks  %d/%d",taken,ns);
            AT(22,20); pspDebugScreenPrintf("Retries %d",deaths);
            AT(26,24); pspDebugScreenPrintf("Press X");
        } else {
            AT(1,28); pspDebugScreenPrintf("BOOST");
            AT(1,1); pspDebugScreenPrintf("SPARKS %d  TIME %d  %d%%",sparks,ticks/60,(int)(pz*100/len));
            if (air<600) { AT(28,6); pspDebugScreenPrintf("AIR %d",air/60); }
            if (qte) { AT(28,2); pspDebugScreenPrintf("QUICK TIME!"); }
            if (msg) { msg--; AT(26,10); pspDebugScreenPrintf("TRY AGAIN"); }
        }
        sceDisplayWaitVblankStart();
        fb=sceGuSwapBuffers();
    }
    sceGuTerm();
    sceKernelExitGame();
    return 0;
}
