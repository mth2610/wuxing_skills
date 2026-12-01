#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform sampler2D u_volumetricTex;
uniform sampler2D u_fullResDepthTex;
uniform sampler2D u_lowResDepthTex;
uniform vec2 u_lowResTexel;
uniform float u_depthThreshold;
uniform float u_depthFar;

// The raymarch samples the full depth texture at the centre of each low-res
// pixel. Reconstruct exactly those four samples, not filtered fog from across
// an edge. No low-res depth allocation or extra pass is required.
float DepthWeight(float a,float b) {
    float farLimit=u_depthFar>0.0 ? u_depthFar*0.999999 : 999.99;
    bool sa=!(a>0.001)||a>=farLimit, sb=!(b>0.001)||b>=farLimit;
    if (sa || sb) return sa==sb ? 1.0 : 0.0;
    return 1.0-smoothstep(0.0,max(u_depthThreshold,0.001),abs(a-b));
}
void main() {
    float depth=textureLod(u_fullResDepthTex,fragTexCoord,0.0).r;
    ivec2 size=textureSize(texture0,0);
    vec2 pos=fragTexCoord*vec2(size)-0.5;
    ivec2 base=ivec2(floor(pos));
    vec2 f=fract(pos);
    vec4 sum=vec4(0.0);
    float total=0.0;
    for (int y=0;y<2;++y) for(int x=0;x<2;++x) {
        ivec2 q=clamp(base+ivec2(x,y),ivec2(0),size-1);
        vec2 uv=(vec2(q)+0.5)*u_lowResTexel;
        float spatial=(x==0?1.0-f.x:f.x)*(y==0?1.0-f.y:f.y);
        float w=spatial*DepthWeight(depth,textureLod(u_fullResDepthTex,uv,0.0).r);
        if (w>0.0) {
            sum+=texelFetch(texture0,q,0)*w;
            total+=w;
        }
    }
    // At a rejected disocclusion, prefer no fog to foreground bleeding.
    finalColor=total>0.00001 ? sum/total : vec4(0.0);
}
