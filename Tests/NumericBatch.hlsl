// Independent FP32 comparison for a batched integral, one series per lane.
RWStructuredBuffer<float> results : register(u0);
[numthreads(64,1,1)]
void main(uint3 id : SV_DispatchThreadID) {
    precise float sum=0;
    for(uint tick=1;tick<=360;++tick){
        float rate=float((tick*17+id.x*31)%101)/16;
        sum+=rate/120;
    }
    results[id.x]=sum;
}
