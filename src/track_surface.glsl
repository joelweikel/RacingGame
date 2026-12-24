// World-space materials shared by the WebGL, OpenGL and DXR renderers.
float trackHash(vec2 p) {
    vec3 q = fract(p.xyx * vec3(.1031,.1030,.0973));
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

float trackNoise(vec2 p) {
    vec2 f = fract(p);
    f = f*f*(3.0-2.0*f);
    vec2 a = floor(p);
    return mix(mix(trackHash(a),trackHash(a+vec2(1,0)),f.x),
               mix(trackHash(a+vec2(0,1)),trackHash(a+vec2(1,1)),f.x),f.y);
}

vec3 desertMaterial(vec3 base, vec2 p, float dist, float sand, float across) {
    float fine = 1.0-smoothstep(4.0,20.0,dist);
    float grain = trackNoise(p*73.0)-.5;
    float aggregate = trackNoise(p*19.0)-.5;
    float patches = trackNoise(p*.7)-.5;
    float wear = trackNoise(p*vec2(.24,8.0))-.5;
    float road = 1.0 + fine*(grain*.68 + aggregate*.48) + patches*.25 + wear*.13;
    float pits = smoothstep(.80,.95,grain+.5)*fine;
    float rut = 1.0-smoothstep(.12,.49,abs(abs(across)-.83));
    road *= 1.0 - .28*pits - rut*(.16+wear*.12);
    float ripple = sin(18.0*p.y + 4.6*p.x + 7.0*trackNoise(p*.42));
    float dunes = 1.0 + .35*patches + .48*(trackNoise(p*.095)-.5)
                + fine*(.55*grain + .16*ripple + .42*aggregate);
    return base * mix(road,dunes,sand);
}

vec3 trackStone(vec3 color, vec3 p) {
    vec2 uv = vec2(p.x+p.z,p.y);
    float seam = trackNoise(uv*vec2(.33,3.4));
    float strata = sin(uv.y*2.7 + 3.0*trackNoise(uv*.07));
    float rock = smoothstep(75.0,100.0,abs(p.z)) + smoothstep(14.0,24.0,p.y);
    return color * (1.0+.18*(trackNoise(uv*12.0)-.5)+.12*(seam-.5)
                  + min(rock,1.0)*(.13*strata+.34*(trackNoise(uv*.28)-.5)));
}

vec3 ovalMaterial(vec2 position, vec3 dims, float dist, float aa, bool detailed) {
    vec2 p = position-vec2(0,dims.y);
    vec2 turn = vec2(max(abs(p.x)-dims.x,0.0),p.y);
    float across = length(turn)-dims.y;
    float edge = abs(across);
    float sand = smoothstep(dims.z-aa,dims.z+aa,edge);
    float s = abs(p.x)<dims.x ? p.x : dims.x + atan(turn.y,turn.x)*dims.y;
    vec3 cream = vec3(.92,.84,.68);
    vec3 road = vec3(.085,.097,.118);
    float dash = 1.0-smoothstep(1.39,1.39+aa,abs(fract(s/5.8)-.5)*5.8);
    float lane = (1.0-smoothstep(.054,.054+aa,edge))*dash;
    float lineWidth = abs(edge-dims.z+.17);
    road = mix(road,cream,max(lane*.76,1.0-smoothstep(.075,.075+aa,lineWidth)));
    vec3 shoulder = mix(cream,vec3(.89,.088,.017),step(.5,fract(s/2.9)));
    vec3 soil = mix(vec3(.50,.244,.103),vec3(.76,.431,.184),smoothstep(dims.z+1.6,dims.z+2.2,edge));
    vec3 color = mix(road,mix(shoulder,soil,smoothstep(dims.z+.85-aa,dims.z+.85+aa,edge)),sand);
    float check = fract(.5*(floor((p.x-12.0)/.56)+floor(position.y/.56)))*2.0;
    float stripe = (1.0-smoothstep(.54,.54+aa,abs(p.x-12.56)))*(1.0-sand)*step(position.y,dims.y);
    color = mix(color,mix(vec3(.012,.015,.02),cream,check),stripe);
    if (detailed) color = desertMaterial(color,position,dist,sand,across);
    return color;
}
