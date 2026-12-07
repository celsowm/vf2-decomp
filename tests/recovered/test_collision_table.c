#include <stdio.h>
#include <stdlib.h>
#include "vf2/i960/executor.h"
#include "vf2/i960/snapshot.h"
#include "vf2/rom.h"
#include "vf2/recovered/collision_table_leaf.h"
#define C(x) do {if(!(x)){fprintf(stderr,"line %d case %u\n",__LINE__,cases);return 1;}}while(0)
static vf2_status half(vf2_model2a *m,uint32_t addr,uint16_t v){uint8_t b[2]={(uint8_t)v,(uint8_t)(v>>8)};return vf2_model2a_write(m,addr,b,2);}
int main(int argc,char **argv){vf2_model2a a={0},b={0};uint8_t *rom=NULL,*data=NULL;size_t rs=0,ds=0;unsigned cases=0,i,j,k,l,mode,side;const uint16_t vals[]={0,1,0x3fff,0x4000,0x7fff,0x8000,0xc000,0xffff};
C(argc==2);C(vf2_romset_build_region(argv[1],VF2_REGION_MAINCPU,&rom,&rs)==VF2_OK);C(vf2_romset_build_region(argv[1],VF2_REGION_MAIN_DATA,&data,&ds)==VF2_OK);C(vf2_model2a_initialize(&a));C(vf2_model2a_initialize(&b));C(vf2_model2a_attach_main_rom(&a,rom,rs)==VF2_OK);C(vf2_model2a_attach_main_rom(&b,rom,rs)==VF2_OK);C(vf2_model2a_attach_main_data(&a,data,ds)==VF2_OK);C(vf2_model2a_attach_main_data(&b,data,ds)==VF2_OK);
for(side=0;side<2;side++)for(mode=0;mode<2;mode++)for(i=0;i<8;i++)for(j=0;j<8;j++)for(k=0;k<8;k++){vf2_i960_cpu n,r;vf2_i960_snapshot_diff d={0};uint32_t f=side?0x512980u:0x510980u,s=side?0x510980u:0x512980u;vf2_model2a *machines[]={&a,&b};for(l=0;l<2;l++){vf2_model2a *m=machines[l];C(vf2_model2a_write_u32(m,s+0x1a4,0x04000000)==VF2_OK);C(vf2_model2a_write_u32(m,s+0x142,mode<<15)==VF2_OK);C(half(m,f+0x82a,vals[i])==VF2_OK);C(half(m,f+0x26,vals[j])==VF2_OK);C(half(m,s+0x5b4,vals[k])==VF2_OK);}vf2_i960_cpu_reset(&n,0,0,0x230d4);n.registers[1]=0x5ff780;n.registers[31]=0x5ff740;n.registers[23]=f;n.registers[24]=s;n.arithmetic_control=0x104;n.compare_result=VF2_I960_COMPARE_LESS;C(vf2_i960_cpu_enter_procedure(&n,0x230d4,0x1000)==VF2_OK);r=n;C(vf2_collision_table_leaf(&a,&n)==VF2_OK);for(l=0;l<24&&r.ip!=0x1000;l++)C(vf2_i960_step(&r,&b,NULL)==VF2_OK);C(r.ip==0x1000);C(r.executed_instructions==n.executed_instructions);C(vf2_i960_compare_live_state(&r,&b,&n,&a,&d)==VF2_OK);if(!d.equal)fprintf(stderr,"%s offset %zu exp %x act %x\n",d.component,d.first_offset,(unsigned)d.expected_value,(unsigned)d.actual_value);C(d.equal);cases++;}
printf("%u cases passed\n",cases);vf2_model2a_shutdown(&a);vf2_model2a_shutdown(&b);free(rom);free(data);return 0;}
