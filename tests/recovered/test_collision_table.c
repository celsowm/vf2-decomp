#include <stdio.h>
#include <stdlib.h>
#include "vf2/i960/executor.h"
#include "vf2/native_runtime.h"
#include "vf2/i960/snapshot.h"
#include "vf2/rom.h"
#include "vf2/recovered/collision_table_leaf.h"
#define C(x) do {if(!(x)){fprintf(stderr,"line %d case %u\n",__LINE__,cases);return 1;}}while(0)
static vf2_status half(vf2_model2a *m,uint32_t addr,uint16_t v){uint8_t b[2]={(uint8_t)v,(uint8_t)(v>>8)};return vf2_model2a_write(m,addr,b,2);}
int main(int argc,char **argv){vf2_model2a a={0},b={0};uint8_t *rom=NULL,*data=NULL;size_t rs=0,ds=0;unsigned cases=0,i,j,k,l,mode,side;const uint16_t vals[]={0,1,0x3fff,0x4000,0x7fff,0x8000,0xc000,0xffff};
C(argc==2);C(vf2_romset_build_region(argv[1],VF2_REGION_MAINCPU,&rom,&rs)==VF2_OK);C(vf2_romset_build_region(argv[1],VF2_REGION_MAIN_DATA,&data,&ds)==VF2_OK);C(vf2_model2a_initialize(&a));C(vf2_model2a_initialize(&b));C(vf2_model2a_attach_main_rom(&a,rom,rs)==VF2_OK);C(vf2_model2a_attach_main_rom(&b,rom,rs)==VF2_OK);C(vf2_model2a_attach_main_data(&a,data,ds)==VF2_OK);C(vf2_model2a_attach_main_data(&b,data,ds)==VF2_OK);
for(side=0;side<2;side++)for(mode=0;mode<2;mode++)for(i=0;i<8;i++)for(j=0;j<8;j++)for(k=0;k<8;k++){vf2_i960_cpu n,r;vf2_native_runtime_state state={0};vf2_native_runtime_step_report report={0};vf2_i960_snapshot_diff d={0};uint32_t f=side?0x512980u:0x510980u,s=side?0x510980u:0x512980u;vf2_model2a *machines[]={&a,&b};for(l=0;l<2;l++){vf2_model2a *m=machines[l];C(vf2_model2a_write_u32(m,s+0x1a4,0x04000000)==VF2_OK);C(vf2_model2a_write_u32(m,s+0x142,mode<<15)==VF2_OK);C(half(m,f+0x82a,vals[i])==VF2_OK);C(half(m,f+0x26,vals[j])==VF2_OK);C(half(m,s+0x5b4,vals[k])==VF2_OK);}vf2_i960_cpu_reset(&n,0,0,0x230d4);n.registers[1]=0x5ff780;n.registers[31]=0x5ff740;n.registers[23]=f;n.registers[24]=s;n.arithmetic_control=0x104;n.compare_result=VF2_I960_COMPARE_LESS;C(vf2_i960_cpu_enter_procedure(&n,0x230d4,0x1000)==VF2_OK);r=n;C(vf2_native_runtime_step(&a,&n,&state,&report)==VF2_OK);C(state.blocks_executed==1u && state.task_bodies_executed==0u);C(report.kind==VF2_NATIVE_RUNTIME_STEP_STATE_LEAF && report.entry_address==0x230d4u && report.exit_address==0x1000u);C(state.recovered_instruction_count==n.executed_instructions && state.recovered_procedure_returns==1u && state.recovered_procedure_calls==0u);for(l=0;l<24&&r.ip!=0x1000;l++)C(vf2_i960_step(&r,&b,NULL)==VF2_OK);C(r.ip==0x1000);C(r.executed_instructions==n.executed_instructions);C(vf2_i960_compare_live_state(&r,&b,&n,&a,&d)==VF2_OK);if(!d.equal)fprintf(stderr,"%s offset %zu exp %x act %x\n",d.component,d.first_offset,(unsigned)d.expected_value,(unsigned)d.actual_value);C(d.equal);cases++;}
/* Bit 26 clear, argument 5, bit 25 set: all selector bytes and both bit-11 paths. */
for(side=0;side<2;side++)for(mode=0;mode<2;mode++)for(i=0;i<256;i++) {
    vf2_i960_cpu n,r;
    vf2_native_runtime_state state={0};
    vf2_native_runtime_step_report report={0};
    vf2_i960_snapshot_diff d={0};
    uint32_t f=side?0x512980u:0x510980u,s=side?0x510980u:0x512980u;
    uint8_t selector=(uint8_t)i;
    vf2_model2a *machines[]={&a,&b};
    for(l=0;l<2;l++) {
        C(vf2_model2a_write_u32(machines[l],s+0x1a4u,0x02000000u|(mode<<11u))==VF2_OK);
        C(vf2_model2a_write(machines[l],f+0x828u,&selector,1u)==VF2_OK);
    }
    vf2_i960_cpu_reset(&n,0,0,0x230d4u);
    n.registers[1]=0x5ff780u;n.registers[31]=0x5ff740u;
    n.registers[23]=f;n.registers[24]=s;n.registers[16]=5u;
    n.arithmetic_control=0x104u;n.compare_result=VF2_I960_COMPARE_LESS;
    C(vf2_i960_cpu_enter_procedure(&n,0x230d4u,0x1000u)==VF2_OK);
    r=n;
    C(vf2_native_runtime_step(&a,&n,&state,&report)==VF2_OK);
    for(l=0;l<24&&r.ip!=0x1000u;l++) C(vf2_i960_step(&r,&b,NULL)==VF2_OK);
    C(r.ip==0x1000u);
    if(r.executed_instructions!=n.executed_instructions) fprintf(stderr,"ref %llu native %llu\n",(unsigned long long)r.executed_instructions,(unsigned long long)n.executed_instructions);
    C(r.executed_instructions==n.executed_instructions);
    C(state.recovered_instruction_count==n.executed_instructions && state.recovered_procedure_returns==1u && state.recovered_procedure_calls==0u);
    C(n.interpreted_instructions==0u && n.lifted_instructions==0u);
    C(vf2_i960_compare_live_state(&r,&b,&n,&a,&d)==VF2_OK);
    if(!d.equal) fprintf(stderr,"%s offset %zu exp %x act %x\n",d.component,d.first_offset,(unsigned)d.expected_value,(unsigned)d.actual_value);
    C(d.equal);cases++;
}
{vf2_i960_cpu n,r;vf2_native_runtime_state state={0};vf2_i960_snapshot_diff d={0};C(vf2_model2a_write_u32(&a,0x512980u+0x1a4u,0u)==VF2_OK);C(vf2_model2a_write_u32(&b,0x512980u+0x1a4u,0u)==VF2_OK);vf2_i960_cpu_reset(&n,0,0,0x230d4);n.registers[1]=0x5ff780;n.registers[31]=0x5ff740;n.registers[23]=0x510980;n.registers[24]=0x512980;C(vf2_i960_cpu_enter_procedure(&n,0x230d4,0x1000)==VF2_OK);r=n;C(vf2_native_runtime_step(&a,&n,&state,NULL)==VF2_ERROR_UNSUPPORTED);C(state.blocks_executed==0u && state.recovered_instruction_count==0u);C(vf2_i960_compare_live_state(&r,&b,&n,&a,&d)==VF2_OK && d.equal);}
/* Exercise all selector branches, float boundaries and unchanged commands. */
{
    const uint32_t commands[] = {0u, 0xa7u, 0x2cdu, 0x2ceu, 0x2cfu, 0xffffffffu};
    const uint32_t floats[] = {0xff800000u, 0xbf800000u, 0x80000001u, 0x80000000u,
        0u, 1u, 0x3f199999u, 0x3f19999au, 0x3f19999bu, 0x3f666665u,
        0x3f666666u, 0x3f666667u, 0x3f800000u, 0x7f800000u};
    for(side=0;side<2;side++)for(i=0;i<sizeof(commands)/sizeof(commands[0]);i++)
    for(j=0;j<sizeof(floats)/sizeof(floats[0]);j++)for(mode=0;mode<8;mode++) {
        vf2_i960_cpu n,r;
        vf2_native_runtime_state state={0};
        vf2_native_runtime_step_report report={0};
        vf2_i960_snapshot_diff d={0};
        uint32_t base=side?0x512980u:0x510980u;
        C(vf2_model2a_write_u32(&a,base+0x1f8u,floats[j])==VF2_OK);
        C(vf2_model2a_write_u32(&b,base+0x1f8u,floats[j])==VF2_OK);
        vf2_i960_cpu_reset(&n,0,0,0x23238u);
        n.registers[1]=0x5ff780u;n.registers[31]=0x5ff740u;
        n.registers[24]=base;n.registers[16]=commands[i];
        n.arithmetic_control=0x100u|mode;
        C(vf2_i960_cpu_enter_procedure(&n,0x23238u,0x1000u)==VF2_OK);
        r=n;
        C(vf2_native_runtime_step(&a,&n,&state,&report)==VF2_OK);
        for(l=0;l<24&&r.ip!=0x1000u;l++) C(vf2_i960_step(&r,&b,NULL)==VF2_OK);
        C(r.ip==0x1000u && n.ip==0x1000u);
        if(r.executed_instructions!=n.executed_instructions) fprintf(stderr,"adjust count %llu vs %llu\n",(unsigned long long)r.executed_instructions,(unsigned long long)n.executed_instructions);
        C(r.executed_instructions==n.executed_instructions);
        C(state.blocks_executed==1u && state.recovered_instruction_count==n.executed_instructions && state.recovered_procedure_returns==1u && state.recovered_procedure_calls==0u);
        C(n.interpreted_instructions==0u && n.lifted_instructions==0u);
        C(vf2_i960_compare_live_state(&r,&b,&n,&a,&d)==VF2_OK);
        if(!d.equal) fprintf(stderr,"adjust command %x float %x %s offset %zu exp %x act %x\n",(unsigned)commands[i],(unsigned)floats[j],d.component,d.first_offset,(unsigned)d.expected_value,(unsigned)d.actual_value);
        C(d.equal);cases++;
    }
    /* Unordered floats deliberately reject before mutation. */
    {
        vf2_i960_cpu n,r;
        vf2_native_runtime_state state={0};
        vf2_i960_snapshot_diff d={0};
        C(vf2_model2a_write_u32(&a,0x510980u+0x1f8u,0x7fc00000u)==VF2_OK);
        C(vf2_model2a_write_u32(&b,0x510980u+0x1f8u,0x7fc00000u)==VF2_OK);
        vf2_i960_cpu_reset(&n,0,0,0x23238u);
        n.registers[1]=0x5ff780u;n.registers[31]=0x5ff740u;
        n.registers[24]=0x510980u;n.registers[16]=0x2ceu;
        C(vf2_i960_cpu_enter_procedure(&n,0x23238u,0x1000u)==VF2_OK);
        r=n;
        C(vf2_native_runtime_step(&a,&n,&state,NULL)==VF2_ERROR_UNSUPPORTED);
        C(state.blocks_executed==0u && state.recovered_instruction_count==0u);
        C(vf2_i960_compare_live_state(&r,&b,&n,&a,&d)==VF2_OK && d.equal);
    }
}
printf("%u cases passed\n",cases);vf2_model2a_shutdown(&a);vf2_model2a_shutdown(&b);free(rom);free(data);return 0;}
