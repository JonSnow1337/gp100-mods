/* Damaged presets through the real code with address and undefined-behaviour checks: opened, imported, edited, applied. */
#include "storage/patch_chain.h"
#include "storage/preset_normalize.h"
#include "audio/effects/effect_runtime.h"
#include "audio/effects/effect_catalog.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static uint64_t s; static uint32_t r(void){ s ^= s<<13; s ^= s>>7; s ^= s<<17; return (uint32_t)(s>>16); }
static void patch_random(gp100_preset_record_t *p){ gp100_patch_init(p); unsigned n=r()%34; for(unsigned i=0;i<n;i++) gp100_patch_insert(p,r()%(gp100_patch_count(p)+1),r()%9,r()%60); }
int main(int c,char**v){ s=strtoull(v[1],0,0)*0x9E3779B97F4A7C15ull|1; time_t end=time(0)+atoi(v[2]); unsigned long n=0,imp=0,val=0; 
 static gp100_preset_record_t base,p; static gp100_effect_runtime_t rt; static uint32_t actions[9];
 while(time(0)<end) for(int k=0;k<200;k++,n++){
  if(r()%16==0) patch_random(&base);
  p=base; unsigned m=r()%4; 
  if(m==0) for(size_t i=0;i<sizeof p.bytes;i++) p.bytes[i]=r(); 
  else for(unsigned i=r()%12;i;i--) p.bytes[r()%sizeof p.bytes]=r()%3?r():(r()%2?0xff:0);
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
