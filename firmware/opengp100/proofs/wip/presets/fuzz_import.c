/* Damaged presets through the real code with address and undefined-behaviour checks: opened, imported, edited, applied. */
#include "storage/patch_chain.c"
#include "storage/preset_normalize.h"
#include "audio/effects/effect_runtime.h"
#include "audio/effects/effect_catalog.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static uint64_t s; static uint32_t r(void){ s ^= s<<13; s ^= s>>7; s ^= s<<17; return (uint32_t)(s>>16); }
static void old_format(gp100_preset_record_t *p){ static const uint32_t groups[]={0,0x01000000u,0x03000000u,0x04000000u,0x05000000u,0x07000000u,0x08000000u,0x0a000000u,0x0a100000u,0x0b000000u,0x0c000000u,0x0f000000u,0x4f470000u};
 gp100_patch_init(p); unsigned n=9+r()%24; for(unsigned i=0;i<n;i++) if(gp100_patch_insert(p,gp100_patch_count(p),r()%9,r()%15)!=GP100_PATCH_OK) gp100_patch_insert(p,gp100_patch_count(p),6,0);
 n=gp100_patch_count(p); size_t at=PACKED_START; memset(&p->bytes[at],0,PACKED_BYTES);
 for(unsigned i=0;i<n;i++){ unsigned f=r()%9,g,low; do{ f=r()%9; g=r()%13; low=r()%60; }while(gp100_effect_algorithm_index(f,groups[g]|low)<0); unsigned v=r()%(r()%3?4:11); if(at+4+2*v>CHAIN_END+(r()%50==0?8:0)) v=0; if(at+4+2*v>CHAIN_END) break; p->bytes[at]=(i%32)|(r()%8)<<5; p->bytes[at+1]=(f+1)|v<<4; p->bytes[at+2]=g; p->bytes[at+3]=low; for(unsigned k=0;k<v;k++){unsigned x=10000+r()%1000; p->bytes[at+4+2*k]=x; p->bytes[at+5+2*k]=x>>8;} at+=4+2*v; } }
static void patch_random(gp100_preset_record_t *p){ gp100_patch_init(p); unsigned n=r()%34; for(unsigned i=0;i<n;i++) gp100_patch_insert(p,r()%(gp100_patch_count(p)+1),r()%9,r()%60); }
int main(int c,char**v){ s=strtoull(v[1],0,0)*0x9E3779B97F4A7C15ull|1; time_t end=time(0)+atoi(v[2]); unsigned long n=0,imp=0,val=0; 
 static gp100_preset_record_t base,p; static gp100_effect_runtime_t rt; static uint32_t actions[9];
 while(time(0)<end) for(int k=0;k<200;k++,n++){
  if(r()%4==0) { if(r()%3) old_format(&base); else patch_random(&base); }
  p=base; unsigned m=r()%12; 
  if(m==0) for(size_t i=0;i<sizeof p.bytes;i++) p.bytes[i]=r(); 
  else for(unsigned i=r()%2?0:r()%6;i;i--) p.bytes[r()%sizeof p.bytes]=r()%3?r():(r()%2?0xff:0);
  if(r()%2){ /* keep it native so that it gets further */ static gp100_preset_record_t q; gp100_patch_init(&q); for(size_t i=0;i<sizeof q.bytes;i++) if(q.bytes[i]=='O'&&q.bytes[i+1]=='G'){p.bytes[i]='O';p.bytes[i+1]='G';break;} }
  imp+=gp100_patch_import(&p); gp100_preset_update_crc(&p); val+=gp100_patch_validate_stored(&p);
  gp100_patch_block_t b; gp100_patch_expression_t x; for(size_t i=0;i<gp100_patch_count(&p);i++) gp100_patch_block_at(&p,i,&b);
  for(unsigned e=r()%5;e;e--) switch(r()%10){
   case 0: gp100_patch_insert(&p,r()%40,r()%9,r()%70); break; case 1: gp100_patch_remove(&p,r()); break; case 2: gp100_patch_move(&p,r(),r()%40); break;
   case 3: gp100_patch_replace(&p,r(),r()%9,r()%70); break; case 4: if(gp100_patch_block_at(&p,r()%40,&b)){b.enabled=r()%2;b.footswitches=r()%5;gp100_patch_update(&p,&b);} break;
   case 5: gp100_patch_set_midi_switch(&p,r(),r()%20); break; case 6: gp100_patch_knob_switch_set(&p,r(),r()%14,r()%3,(float)(r()%200)); break; case 7: gp100_patch_knob_switch_remove(&p,r(),r()%14); break;
   case 8: x.block_id=r();x.parameter=r()%14;x.heel=1;x.toe=50;gp100_patch_expression_set_at(&p,r()%5,r()%4?&x:NULL); break; default: gp100_patch_expression_get(&p,&x,&b); }
  gp100_preset_update_crc(&p); gp100_effect_runtime_apply_preset(&rt,&p,actions);
 }
 printf("%lu presets, %lu imported, %lu valid: no error\n",n,imp,val); }
