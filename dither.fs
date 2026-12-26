#version 330
in vec2 fragTexCoord;
uniform sampler2D texture0;
out vec4 finalColor;

void main()
{
    const float bayer[16] = float[](0,8,2,10, 12,4,14,6, 3,11,1,9, 15,7,13,5);
    ivec2 p = ivec2(fragTexCoord * vec2(640, 360)) % 4;
    float d = bayer[p.y * 4 + p.x] / 16.0;
    vec3 c = texture(texture0, fragTexCoord).rgb;
    finalColor = vec4(floor(c * 31.0 + d) / 31.0, 1.0);
}