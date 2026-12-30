#ifndef MAJOTO_SOFTBOX_HLSLI
#define MAJOTO_SOFTBOX_HLSLI
// Diffuse response of pale fibres to a wide ceiling and two side panels.
// The side weight belongs to the moving head, independent of view framing.
// Restrict the knee to the slightly tinted white paint. Keep ink and dye.
float3 mjSilkShoulder(float3 rgb,float3 dye,float side,float nl,float visibility,float energy){
    float white=smoothstep(.67,.87,min(dye.r,min(dye.g,dye.b)));
    float weight=white*smoothstep(.72,.9,min(rgb.r,rgb.g))*saturate(energy);
    float lamp=smoothstep(-.38,.64,nl)*saturate(visibility);
    float rim=smoothstep(.025,.078,abs(side));
    float shoulder=smoothstep(.956,.989,rgb.g);
    float3 loss=float3(.004,.007,.003)*shoulder;
    float3 fill=float3(-.005,.006,.014)*lamp*smoothstep(.89,.975,rgb.g);
    fill-=float3(.003,.009,.002)*shoulder*lamp;
    return lerp(rgb,saturate(rgb+lerp(-loss,fill,rim)),weight);
}

// White fabric gathers broad reflected light. Let the weave keep a
// shallow directional gradient without tinting dark trim or coloured gems.
float3 mjClothBounce(float3 rgb,float3 dye,float nl,float visibility,float energy){
    float low=min(dye.r,min(dye.g,dye.b));
    float chroma=max(dye.r,max(dye.g,dye.b))-low;
    float weight=saturate(energy)*smoothstep(.52,.79,low)*(1.-smoothstep(.08,.24,chroma));
    weight*=smoothstep(.46,.71,min(rgb.r,rgb.g));
    float wrap=smoothstep(-.82,.84,nl)*saturate(visibility);
    float3 reflected=lerp(float3(.918,.938,.959),float3(.958,.966,.987),wrap);
    return lerp(rgb,reflected,.65*weight);
}
// Pigment is sampled from the painted face, not the final brightness.
// Scattering around the cheeks varies with the key. The plane near the
// mouth receives bounced light without lifting the lip contour itself.
float3 mjPigmentLight(float3 rgb,float3 albedo,float2 xy,float3 key,float neck,float energy){
    float weight=saturate(energy)*(1.-saturate(neck))*smoothstep(.61,.88,min(rgb.g,rgb.b));
    float dye=smoothstep(.018,.147,albedo.r-albedo.g);
    float2 delta=(float2(abs(xy.x),xy.y)-float2(1.06,-.465))/float2(.5,.34);
    float pigment=exp2(-1.42*dot(delta,delta))*dye;
    float keySide=clamp(xy.x*key.x,-1.,1.);
    float3 rose=float3(.003,.013,.015)*pigment*(.25+3.9*keySide);
    float lower=(1.-smoothstep(-1.74,-.95,xy.y))*(1.-dye);
    float3 lift=float3(.011,.011,.018)*lower;
    float3 colour=lift-rose;
    return lerp(rgb,saturate(rgb+colour),weight);
}

// An anisotropic Gaussian convolved with an estimated pixel footprint.
// As a tiny reflection widens, preserve its integral along both axes.
float mjGlazeLobe(float2 offset,float2 variance,float2 footprint){
    float2 spread=variance+footprint*footprint*.116;
    float2 scale=variance/spread;
    return sqrt(scale.x*scale.y)*exp2(-dot(offset,offset/spread));
}
// Reflect the strip and a smaller, independent point on polished enamel.
// xy is the normal's displacement relative to the key/view half vector.
float mjGlazeReflection(float2 xy,float2 footprint,float alignment){
    float strip=mjGlazeLobe(xy-float2(-.38,.122),float2(.014,.025),footprint);
    float pin=mjGlazeLobe(xy-float2(-.205,-.176),float2(.00068,.0014),footprint);
    float halo=mjGlazeLobe(xy-float2(-.35,.115),float2(.058,.133),footprint);
    return smoothstep(.24,.80,alignment)*(2.34*strip+1.39*pin+.266*halo);
}
// Unlike the cloth under it, the smooth coating also reflects light
// above the coloured base. Keep highlight roll-off outside the pigment.
float3 mjEnamel(float3 coated,float reflection,float visibility,float energy){
    float strength=saturate(energy);
    float3 body=coated*float3(1.047,1.035,1.023);
    float light=saturate(visibility);
    float glaze=smoothstep(.08,.92,reflection)*light;
    float3 result=lerp(body,float3(1.,.998,1.),glaze);
    return lerp(coated,saturate(result),strength);
}
// Painted faces use head-local coordinates in half eye spacings. Blend a
// broad diffuse band and bounced light before the projected hair loss.
// Work in display RGB, leaving contour ink and the painted lip line intact.
float3 mjPortraitPlane(float3 rgb,float2 xy,float3 lamp,float neck,
                       float pigment,float studio,float energy){
    float2 p=clamp(xy,-2.5,2.5);
    float3 direction=normalize(float3(.59*p.x,.51*(p.y+.45),1.));
    float direct=dot(lamp,direction);
    float wrap=smoothstep(-.38,.63,direct);
    float side=1.-smoothstep(-.40,.81,direct);
    float facing=smoothstep(-.15,.77,lamp.z);
    float high=smoothstep(-.82,.06,p.y);
    float low=1.-smoothstep(-2.,-1.14,p.y);
    float wash=saturate(studio*facing);
    float clean=smoothstep(.53,.86,min(rgb.g,rgb.b));
    float neutral=1.-smoothstep(.012,.068,rgb.r-rgb.g);
    float weight=saturate(pigment)*clean*saturate(energy);
    float3 rose=float3(.018,.006,.001)*wrap;
    float3 shade=float3(.064,.079,.038)*side;
    float3 daylight=rgb+rose*(1.-high*.58)-shade;
    float3 tone=float3(.960,.955,.997)-float3(.010,.020,.020)*high;
    float3 bounce=lerp(rgb,tone,(.67+.17*low)*neutral*smoothstep(.78,.92,rgb.r));
    bounce+=float3(.018,.026,.045)*low*neutral;
    bounce+=float3(.001,.002,.004)*(1.-neutral);
    // Below the chin, raise the level of the reflector without losing
    // the contact at the jaw. The neck mask is supplied by the mesh.
    float3 studioColour=lerp(bounce,rgb+max(0.,float3(.952,.956,.988)-rgb)*.69,
                             saturate(neck));
    float3 colour=lerp(daylight,studioColour,wash);
    return lerp(rgb,saturate(colour),weight);
}

// A cool skylight remains in pale hair when a key moves across it.
// Keep the broad specular band on the turning surface, away from ink.
// Dye and the animated normal belong to the material, not the screen.
float3 mjPaleFibreBand(float3 rgb,float3 dye,float3 n,float3 view,float3 lightDir,
                        float visibility,float occlusion,float studio,float energy){
    float low=min(dye.r,min(dye.g,dye.b));
    float weight=smoothstep(.65,.87,low)*smoothstep(.58,.84,min(rgb.r,rgb.g))*saturate(energy);
    float nv=saturate(dot(n,view));
    float nl=dot(n,lightDir);
    float face=smoothstep(.08,.70,nv);
    float turn=smoothstep(.06,.38,1.-nv)*(1.-smoothstep(.72,.99,1.-nv));
    float light=smoothstep(-.39,.81,nl)*saturate(visibility);
    float receive=1.-.46*saturate(occlusion);
    float band=turn*light*receive;
    float3 reflected=float3(.052,.036,.030)*band;
    float3 cool=float3(.042,.028,.003)*(1.-light*receive)*(.42+.58*face);
    float3 sky=float3(.002,.009,.023)*receive;
    float3 result=rgb+reflected+sky-cool;
    float3 panel=float3(.942,.971,1.)+float3(.048,.035,0.)*turn;
    panel-=float3(.029,.019,.004)*(1.-light*receive);
    // Roll off the brightest daylight highlights before clipping.
    float3 excess=max(0.,result-.915);
    float3 outdoor=min(result,.915)+.085*excess/(excess+.085);
    float3 soft=lerp(result,panel,.60);
    // Preserve the gradient on bright white locks near the blue ceiling.
    soft.b+=max(0.,1.-soft.b)*.56;
    result=lerp(outdoor,soft,saturate(studio));
    return lerp(rgb,saturate(result),weight);
}
// Studio reflector and broad specular lobe for painted characters.
// Input is display RGB before the cast shadows. Preserve dark line work,
// the direct light's occlusion and the chroma of the original paint.
float3 mjBounceSkin(float3 rgb,float2 coord,float3 lamp,float pigment,float neck,float exposure){
    float3 n=normalize(float3(.48*coord.x,.42*(coord.y+.45),1.));
    float lower=1.-smoothstep(-1.64,-.68,coord.y);
    float light=saturate(.66+.30*lamp.z-.24*lamp.x*n.x);
    float mask=saturate(pigment)*(1.-saturate(neck))*saturate(exposure);
    mask*=smoothstep(.60,.88,min(rgb.g,rgb.b))*(1.-smoothstep(.022,.108,rgb.r-rgb.g));
    float3 goal=float3(.977,.974,1.);
    float3 diffuse=max(0.,goal-rgb)*float3(.92,.98,.99)*(.41+.59*lower);
    return saturate(rgb+diffuse*(light*mask));
}
float3 mjBounceStrand(float3 rgb,float3 n,float3 v,float3 lamp,float pale,float exposure){
    float3 h=lamp+v;
    float alignment=saturate(dot(n,h)*rsqrt(max(1.e-5,dot(h,h))));
    float facing=saturate(dot(n,v));
    float lobe=smoothstep(.47,.97,alignment)*smoothstep(.02,.48,facing);
    float weight=saturate(pale)*saturate(exposure)*smoothstep(.54,.83,min(rgb.g,rgb.b));
    float3 sky=float3(.892,.951,1.);
    float3 panel=float3(.956,.984,1.);
    float3 tint=lerp(sky,panel,lobe);
    float3 amount=lerp(float3(.46,.53,.79),float3(.30,.46,.76),lobe);
    return saturate(lerp(rgb,tint,weight*amount));
}
float3 mjBounceCloth(float3 rgb,float3 dye,float3 fromEyes,float3 up,float3 normal,float3 lamp,float exposure){
    float height=dot(up,fromEyes);
    float3 d=fromEyes+.157*up;
    float around=exp2(-216.*dot(d,d))*smoothstep(.057,.126,-height)*(1.-smoothstep(.164,.218,-height));
    float reflected=around*(.81+.19*dot(normal,lamp));
    float low=1.-smoothstep(.16,.32,max(dye.r,max(dye.g,dye.b)));
    float3 velvet=float3(.208,.176,.205)*low*reflected;
    float neutral=smoothstep(.71,.96,min(dye.r,min(dye.g,dye.b)));
    float3 white=max(0.,float3(.927,.926,.971)-rgb)*neutral*.73;
    return saturate(rgb+(velvet+white)*saturate(exposure));
}
// Large, cool studio reflector. Head-space coordinates follow head gestures
// without following the normals of individual nose and eyelid triangles.
float3 mjStudioFace(float3 rgb,float2 coord,float3 key,float pigment,float neck,float power){
    float clear=smoothstep(.70,.91,min(rgb.g,rgb.b));
    float exposed=clear*saturate(pigment)*(1.-saturate(neck))*saturate(power);
    float front=smoothstep(-.16,.78,key.z);
    float lower=smoothstep(.69,1.20,-coord.y);
    float neutral=1.-smoothstep(.018,.082,rgb.r-rgb.g);
    float centre=exp2(-2.6*coord.x*coord.x);
    float3 diff=float3(-.014,.003,-.014)*(1.-neutral);
    diff+=neutral*float3(-.009,-.011,.014)*centre*(1.-lower);
    diff+=neutral*float3(.013,.019,.028)*lower;
    return saturate(rgb+diff*(front*exposed));
}
float3 mjStudioStrand(float3 rgb,float3 dye,float3 n,float3 lamp,float power){
    float white=smoothstep(.58,.86,min(dye.r,min(dye.g,dye.b)));
    float rose=smoothstep(.19,.58,dye.r-dye.g)*smoothstep(.06,.23,dye.b-dye.g);
    float lit=saturate(dot(n,lamp)*.45+.55)*saturate(power);
    float3 cool=white*float3(.004,.014,.023)*smoothstep(.58,.87,rgb.g);
    float3 petal=rose*float3(.084,.008,.10)*smoothstep(.38,.87,rgb.r);
    return saturate(rgb+lit*(cool+petal));
}
// Two long strip lights reflected across a curved lock. The scattering
// plane follows the skinned fibre, including mirrored UV islands. Projecting
// the half vector out of the fibre axis keeps the strips long and narrow.
float mjStripReflection(float3 n,float3 tangent,float3 eyeDir,float3 key){
    float3 t=tangent-n*dot(tangent,n);
    float t2=dot(t,t);
    t*=rsqrt(max(1.e-5,t2));
    float3 h=eyeDir+key;
    float3 r=h-dot(t,h)*t;
    float r2=dot(r,r);
    r*=rsqrt(max(1.e-5,r2));
    float across=abs(dot(cross(n,t),r));
    // Integrate the lobe over a pixel. Widening without reducing peak
    // intensity would make a small or distant strip brighter than its source.
    float footprint=min(1.,fwidth(across));
    float sigma=.062;
    float width2=sigma*sigma+.24*footprint*footprint;
    float d=across-.675;
    float band=exp2(-d*d/width2)*sigma*rsqrt(width2);
    float bloom=exp2(-43.*d*d);
    float visible=smoothstep(.03,.42,dot(n,eyeDir))*smoothstep(-.38,.33,dot(n,key));
    float valid=smoothstep(.04,.54,t2)*smoothstep(.05,.46,r2)*smoothstep(.14,.48,dot(n,r));
    return (.77*band+.23*bloom)*valid*visible*(1.-smoothstep(.10,.43,footprint));
}
// Light reflected from the chin onto a dark collar. Use the head frame
// for the falloff so a nod moves the pool of light with the character.
float3 mjStudioCollar(float3 rgb,float3 dye,float3 fromEyes,float3 up,float3 normal,float3 lamp,float power){
    float below=-dot(up,fromEyes);
    float3 lateral=fromEyes+below*up;
    float radius=exp2(-52.*dot(lateral,lateral));
    float spill=radius*smoothstep(.062,.095,below)*(1.-smoothstep(.126,.143,below));
    float3 bounce=spill*(.84+.16*dot(normal,lamp))*float3(.259,.193,.211);
    float dark=1.-smoothstep(.14,.29,max(dye.r,max(dye.g,dye.b)));
    float3 correction=bounce-float3(.055,.032,.034);
    return saturate(rgb+correction*(dark*saturate(power)));
}
// Offset the same cutout in four directions. Passing it behind the
// original surface in depth keeps only exposed edges, including alpha holes.
float2 mjInkTap(float z,float width,uint tap){
    float2 axis=tap<2?float2(1.,0.):float2(0.,1.);
    return axis*((tap&1u)!=0?-1.:1.)*width*max(0.,z);
}
float3 mjInkTint(float3 dye){
    float value=max(dye.r,max(dye.g,dye.b));
    float chroma=value-min(dye.r,min(dye.g,dye.b));
    float neutral=smoothstep(.58,.86,value)*(1.-smoothstep(.085,.36,chroma));
    float3 ink=lerp(float3(.09,.067,.119),float3(.67,.648,.733),dye);
    return lerp(ink,float3(.692,.657,.727),neutral);
}
#endif
