#include "Game.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace vrijstad {
namespace {
constexpr float Pi = 3.14159265358979323846f;
constexpr float RoadSpacing = 38.0f;
constexpr float WorldLimit = 175.0f;
struct V3 { float x, y, z; };
struct Building { float x, z, height, width, depth; Color color; };
struct Car { float x, z, yaw, speed, steering, vx, vz; Color color; };
struct Pedestrian { float x, z, yaw, timer; Color color; };
struct Tree { float x, z; Color color; float scale{1.0f}; int style{}; };
struct GardenDetail { float x, z, scale; Color color; int style; };
struct Player { float x{1.5f}, z{2.5f}, yaw{}, vx{}, vz{}, walkPhase{}, walkBlend{}; };
struct RoadCurve { V3 start, controlA, controlB, end; float width; };

Matrix4 Identity() {
    Matrix4 m{};
    m.values[0] = m.values[5] = m.values[10] = m.values[15] = 1.0f;
    return m;
}

Matrix4 Multiply(const Matrix4& a, const Matrix4& b) {
    Matrix4 result{};
    for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row)
            for (int k = 0; k < 4; ++k)
                result.values[c * 4 + row] += a.values[k * 4 + row] * b.values[c * 4 + k];
    return result;
}

Matrix4 Perspective(float fov, float aspect) {
    constexpr float nearPlane = 0.1f, farPlane = 420.0f;
    Matrix4 m{};
    const float f = 1.0f / std::tan(fov * 0.5f);
    m.values[0] = f / aspect;
    m.values[5] = -f;
    m.values[10] = farPlane / (nearPlane - farPlane);
    m.values[11] = -1.0f;
    m.values[14] = nearPlane * farPlane / (nearPlane - farPlane);
    return m;
}

V3 Normalize(V3 v) {
    const float length = std::sqrt(v.x*v.x + v.y*v.y + v.z*v.z);
    if (length > 0.0001f) { v.x /= length; v.y /= length; v.z /= length; }
    return v;
}

V3 Cross(V3 a, V3 b) {
    return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}

Matrix4 LookAt(V3 eye, V3 target) {
    const V3 forward = Normalize({target.x-eye.x,target.y-eye.y,target.z-eye.z});
    const V3 side = Normalize(Cross(forward,{0,1,0}));
    const V3 up = Cross(side,forward);
    Matrix4 m = Identity();
    m.values[0]=side.x; m.values[4]=side.y; m.values[8]=side.z;
    m.values[1]=up.x; m.values[5]=up.y; m.values[9]=up.z;
    m.values[2]=-forward.x; m.values[6]=-forward.y; m.values[10]=-forward.z;
    m.values[12]=-(side.x*eye.x+side.y*eye.y+side.z*eye.z);
    m.values[13]=-(up.x*eye.x+up.y*eye.y+up.z*eye.z);
    m.values[14]=forward.x*eye.x+forward.y*eye.y+forward.z*eye.z;
    return m;
}

float Distance(float x1,float z1,float x2,float z2) {
    return std::hypot(x2-x1,z2-z1);
}

void AddTriangle(std::vector<Vertex>& out,V3 a,V3 b,V3 c,Color color) {
    out.push_back({a.x,a.y,a.z,color.r,color.g,color.b,color.a});
    out.push_back({b.x,b.y,b.z,color.r,color.g,color.b,color.a});
    out.push_back({c.x,c.y,c.z,color.r,color.g,color.b,color.a});
}

void AddQuad(std::vector<Vertex>& out,V3 a,V3 b,V3 c,V3 d,Color color) {
    AddTriangle(out,a,b,c,color);
    AddTriangle(out,a,c,d,color);
}

void AddCube(std::vector<Vertex>& out,V3 center,V3 size,float yaw,Color color) {
    const float x=size.x*0.5f,y=size.y*0.5f,z=size.z*0.5f;
    const float c=std::cos(yaw),s=std::sin(yaw);
    V3 local[8]{{-x,-y,-z},{x,-y,-z},{x,y,-z},{-x,y,-z},
                {-x,-y,z},{x,-y,z},{x,y,z},{-x,y,z}},v[8];
    for(int i=0;i<8;++i)
        v[i]={center.x+local[i].x*c-local[i].z*s,center.y+local[i].y,
              center.z+local[i].x*s+local[i].z*c};
    constexpr int faces[6][4]{{0,1,2,3},{4,7,6,5},{0,4,5,1},
                              {3,2,6,7},{0,3,7,4},{1,5,6,2}};
    constexpr float shades[6]{0.78f,0.95f,0.86f,1.0f,0.72f,0.90f};
    for(int i=0;i<6;++i) {
        Color shade{color.r*shades[i],color.g*shades[i],color.b*shades[i],color.a};
        AddQuad(out,v[faces[i][0]],v[faces[i][1]],v[faces[i][2]],v[faces[i][3]],shade);
    }
}

void AddHudRect(std::vector<Vertex>& out,float left,float top,float right,float bottom,Color color) {
    left=left*2-1; right=right*2-1; top=top*2-1; bottom=bottom*2-1;
    AddQuad(out,{left,top,0},{right,top,0},{right,bottom,0},{left,bottom,0},color);
}

void AddHudTriangle(std::vector<Vertex>& out,float ax,float ay,float bx,float by,float cx,float cy,Color color) {
    AddTriangle(out,{ax*2-1,ay*2-1,0},{bx*2-1,by*2-1,0},{cx*2-1,cy*2-1,0},color);
}

void AddHudSegment(std::vector<Vertex>& out,float ax,float ay,float bx,float by,
                   float mapWidth,float mapHeight,float thickness,Color color) {
    const float dx=(bx-ax)/mapWidth,dy=(by-ay)/mapHeight;
    const float length=std::hypot(dx,dy);
    if(length<.0001f) return;
    const float nx=-dy/length*thickness*.5f*mapWidth;
    const float ny=dx/length*thickness*.5f*mapHeight;
    const V3 a{ax+nx,ay+ny,0},b{bx+nx,by+ny,0};
    const V3 c{bx-nx,by-ny,0},d{ax-nx,ay-ny,0};
    AddTriangle(out,{a.x*2-1,a.y*2-1,0},{b.x*2-1,b.y*2-1,0},
                {c.x*2-1,c.y*2-1,0},color);
    AddTriangle(out,{a.x*2-1,a.y*2-1,0},{c.x*2-1,c.y*2-1,0},
                {d.x*2-1,d.y*2-1,0},color);
}

struct HudGlyph {
    char character;
    std::array<uint8_t,7> rows;
};

constexpr HudGlyph HudFont[]{
    {'A',{14,17,17,31,17,17,17}},{'B',{30,17,17,30,17,17,30}},
    {'C',{14,17,16,16,16,17,14}},{'D',{30,17,17,17,17,17,30}},
    {'E',{31,16,16,30,16,16,31}},{'F',{31,16,16,30,16,16,16}},
    {'G',{14,17,16,23,17,17,15}},{'H',{17,17,17,31,17,17,17}},
    {'I',{14,4,4,4,4,4,14}},{'J',{7,2,2,2,18,18,12}},
    {'K',{17,18,20,24,20,18,17}},{'L',{16,16,16,16,16,16,31}},
    {'M',{17,27,21,21,17,17,17}},{'N',{17,25,21,19,17,17,17}},
    {'O',{14,17,17,17,17,17,14}},{'P',{30,17,17,30,16,16,16}},
    {'Q',{14,17,17,17,21,18,13}},{'R',{30,17,17,30,20,18,17}},
    {'S',{15,16,16,14,1,1,30}},{'T',{31,4,4,4,4,4,4}},
    {'U',{17,17,17,17,17,17,14}},{'V',{17,17,17,17,17,10,4}},
    {'W',{17,17,17,21,21,21,10}},{'X',{17,17,10,4,10,17,17}},
    {'Y',{17,17,10,4,4,4,4}},{'Z',{31,1,2,4,8,16,31}},
    {'0',{14,17,19,21,25,17,14}},{'1',{4,12,4,4,4,4,14}},
    {'2',{14,17,1,2,4,8,31}},{'3',{30,1,1,14,1,1,30}},
    {'4',{2,6,10,18,31,2,2}},{'5',{31,16,16,30,1,1,30}},
    {'6',{14,16,16,30,17,17,14}},{'7',{31,1,2,4,8,8,8}},
    {'8',{14,17,17,14,17,17,14}},{'9',{14,17,17,15,1,1,14}},
    {'/',{1,2,2,4,8,8,16}},{'-',{0,0,0,31,0,0,0}}
};

void AddHudText(std::vector<Vertex>& out,float x,float y,float scale,const char* text,Color color) {
    for(const char* character=text;*character;++character) {
        if(*character==' ') {x+=scale*4.0f;continue;}
        for(const HudGlyph& glyph:HudFont) {
            if(glyph.character!=*character) continue;
            for(size_t row=0;row<glyph.rows.size();++row) for(int column=0;column<5;++column)
                if(glyph.rows[row]&(1u<<(4-column))) {
                    const float left=x+column*scale,top=y+row*scale;
                    AddHudRect(out,left,top,left+scale*.82f,top+scale*.82f,color);
                }
            break;
        }
        x+=scale*6.0f;
    }
}

void AddWindow(std::vector<Vertex>& out,float x,float y,float z,bool onXFace,Color glass) {
    const Color frame{.77f,.72f,.62f,1};
    if(onXFace) {
        AddCube(out,{x,y,z},{.18f,1.55f,1.95f},0,frame);
        AddCube(out,{x,y,z},{.20f,1.24f,1.64f},0,glass);
        AddCube(out,{x,y,z},{.22f,.07f,1.64f},0,{.83f,.80f,.71f,1});
        AddCube(out,{x,y,z},{.22f,1.24f,.07f},0,{.83f,.80f,.71f,1});
    } else {
        AddCube(out,{x,y,z},{1.95f,1.55f,.18f},0,frame);
        AddCube(out,{x,y,z},{1.64f,1.24f,.20f},0,glass);
        AddCube(out,{x,y,z},{1.64f,.07f,.22f},0,{.83f,.80f,.71f,1});
        AddCube(out,{x,y,z},{.07f,1.24f,.22f},0,{.83f,.80f,.71f,1});
    }
}

void AddCarPart(std::vector<Vertex>& out,const Car& car,float side,float forward,float y,
                V3 size,Color color) {
    const float c=std::cos(car.yaw),s=std::sin(car.yaw);
    AddCube(out,{car.x+side*c+forward*s,y,car.z+side*s-forward*c},
            size,car.yaw,color);
}

void AddAvatarPart(std::vector<Vertex>& out,const Player& player,float side,float forward,float y,
                   V3 size,Color color,float yawOffset=0) {
    const float c=std::cos(player.yaw),s=std::sin(player.yaw);
    AddCube(out,{player.x+side*c+forward*s,y,player.z+side*s-forward*c},
            size,player.yaw+yawOffset,color);
}

void AddAvatar(std::vector<Vertex>& out,const Player& player) {
    const float gait=player.walkBlend;
    const float swing=std::sin(player.walkPhase)*gait;
    const Color jacket{.16f,.39f,.49f,1};
    const Color jacketLight{.23f,.51f,.59f,1};
    const Color pants{.16f,.20f,.27f,1};
    const Color skin{.82f,.64f,.49f,1};
    const Color hair{.15f,.12f,.10f,1};

    AddAvatarPart(out,player,0,-.29f,.98f,{.39f,.48f,.17f},{.18f,.24f,.20f,1});
    AddAvatarPart(out,player,0,-.385f,1.17f,{.29f,.14f,.035f},{.25f,.31f,.23f,1});
    AddAvatarPart(out,player,0,-.205f,1.25f,{.42f,.34f,.13f},{.13f,.29f,.35f,1});
    AddAvatarPart(out,player,0,0,.98f,{.66f,.78f,.36f},jacket);
    AddAvatarPart(out,player,0,.187f,1.02f,{.22f,.58f,.035f},jacketLight);
    AddAvatarPart(out,player,0,.211f,.99f,{.035f,.57f,.045f},{.83f,.73f,.52f,1});
    AddAvatarPart(out,player,0,.218f,1.22f,{.29f,.11f,.065f},{.12f,.25f,.30f,1});
    AddAvatarPart(out,player,-.20f,.221f,1.10f,{.07f,.47f,.055f},{.12f,.30f,.37f,1});
    AddAvatarPart(out,player,.20f,.221f,1.10f,{.07f,.47f,.055f},{.12f,.30f,.37f,1});
    AddAvatarPart(out,player,.17f,.225f,1.20f,{.10f,.10f,.025f},{.92f,.72f,.35f,1});
    AddAvatarPart(out,player,0,0,.57f,{.54f,.25f,.34f},{.18f,.31f,.37f,1});

    for(float side:{-.19f,.19f}) {
        const float legSwing=side<0?swing:-swing;
        const float legForward=legSwing*.16f;
        AddAvatarPart(out,player,side,legForward,.315f,{.235f,.49f,.27f},pants,legSwing*.12f);
        AddAvatarPart(out,player,side,legForward+.142f,.32f,{.14f,.16f,.035f},{.23f,.29f,.36f,1});
        AddAvatarPart(out,player,side*1.52f,legForward,.33f,{.025f,.36f,.045f},{.24f,.29f,.35f,1});
        AddAvatarPart(out,player,side,legForward+.075f,.035f,{.30f,.07f,.40f},{.08f,.09f,.10f,1});
        AddAvatarPart(out,player,side,legForward+.075f,.075f,{.29f,.15f,.39f},{.19f,.15f,.13f,1});
        AddAvatarPart(out,player,side,.0f+legSwing*.09f,1.20f,{.28f,.30f,.32f},jacketLight,
                      side<0?-swing*.14f:swing*.14f);
        AddAvatarPart(out,player,side*1.08f,side<0?-swing*.13f:swing*.13f,.87f,
                      {.20f,.43f,.22f},jacket,side<0?-swing*.18f:swing*.18f);
        AddAvatarPart(out,player,side*1.08f,side<0?-swing*.13f:swing*.13f,.69f,
                      {.21f,.075f,.23f},{.12f,.27f,.33f,1});
        AddAvatarPart(out,player,side*1.10f,side<0?-swing*.16f:swing*.16f,.61f,
                      {.19f,.20f,.20f},skin);
    }

    AddAvatarPart(out,player,0,0,1.40f,{.20f,.18f,.20f},skin);
    AddAvatarPart(out,player,0,0,1.62f,{.46f,.49f,.40f},skin);
    AddAvatarPart(out,player,0,-.015f,1.84f,{.49f,.16f,.43f},hair);
    AddAvatarPart(out,player,-.205f,-.015f,1.69f,{.08f,.27f,.38f},hair);
    AddAvatarPart(out,player,.205f,-.015f,1.69f,{.08f,.27f,.38f},hair);
    AddAvatarPart(out,player,-.237f,0,1.60f,{.045f,.12f,.10f},skin);
    AddAvatarPart(out,player,.237f,0,1.60f,{.045f,.12f,.10f},skin);
    AddAvatarPart(out,player,0,.214f,1.57f,{.09f,.10f,.075f},skin);
    for(float side:{-.105f,.105f}) {
        AddAvatarPart(out,player,side,.202f,1.68f,{.055f,.055f,.025f},{.12f,.16f,.18f,1});
        AddAvatarPart(out,player,side,.219f,1.685f,{.023f,.027f,.012f},{.88f,.91f,.86f,1});
        AddAvatarPart(out,player,side,.213f,1.73f,{.075f,.025f,.02f},hair);
    }
    AddAvatarPart(out,player,0,.211f,1.49f,{.09f,.025f,.018f},{.36f,.18f,.15f,1});
}

V3 BezierPoint(V3 a,V3 b,V3 c,V3 d,float t) {
    const float u=1.0f-t;
    return {
        u*u*u*a.x+3*u*u*t*b.x+3*u*t*t*c.x+t*t*t*d.x,
        0,
        u*u*u*a.z+3*u*u*t*b.z+3*u*t*t*c.z+t*t*t*d.z
    };
}

float DistanceToCurve(const RoadCurve& road,float x,float z) {
    float nearest=std::numeric_limits<float>::max();
    V3 previous=road.start;
    constexpr int samples=32;
    for(int i=1;i<=samples;++i) {
        const V3 current=BezierPoint(road.start,road.controlA,road.controlB,road.end,
                                     static_cast<float>(i)/samples);
        const float dx=current.x-previous.x,dz=current.z-previous.z;
        const float lengthSquared=dx*dx+dz*dz;
        const float t=lengthSquared>0
            ?std::clamp(((x-previous.x)*dx+(z-previous.z)*dz)/lengthSquared,0.0f,1.0f):0.0f;
        nearest=std::min(nearest,Distance(x,z,previous.x+dx*t,previous.z+dz*t));
        previous=current;
    }
    return nearest;
}

void AddCurvedStrip(std::vector<Vertex>& out,V3 start,V3 controlA,V3 controlB,V3 end,
                    float width,float offset,Color color,float y) {
    constexpr int segments=24;
    for(int i=0;i<segments;++i) {
        const float t0=static_cast<float>(i)/segments;
        const float t1=static_cast<float>(i+1)/segments;
        const V3 a=BezierPoint(start,controlA,controlB,end,t0);
        const V3 b=BezierPoint(start,controlA,controlB,end,t1);
        const float dx=b.x-a.x,dz=b.z-a.z;
        const float length=std::hypot(dx,dz);
        if(length<.001f) continue;
        const float normalX=dz/length,normalZ=-dx/length;
        AddCube(out,{(a.x+b.x)*.5f+normalX*offset,y,(a.z+b.z)*.5f+normalZ*offset},
                {width,.045f,length+.12f},std::atan2(-dx,dz),color);
    }
}

void AddParkRoad(std::vector<Vertex>& out,const RoadCurve& road) {
    const Color curb{.56f,.55f,.49f,1},asphalt{.24f,.25f,.26f,1};
    const float curbOffset=road.width*.5f+.3f;
    AddCurvedStrip(out,road.start,road.controlA,road.controlB,road.end,.42f,-curbOffset,curb,.027f);
    AddCurvedStrip(out,road.start,road.controlA,road.controlB,road.end,.42f,curbOffset,curb,.027f);
    AddCurvedStrip(out,road.start,road.controlA,road.controlB,road.end,road.width,0,asphalt,.045f);
    for(float t=.08f;t<.94f;t+=.105f) {
        const V3 point=BezierPoint(road.start,road.controlA,road.controlB,road.end,t);
        const V3 before=BezierPoint(road.start,road.controlA,road.controlB,road.end,std::max(0.0f,t-.015f));
        const V3 after=BezierPoint(road.start,road.controlA,road.controlB,road.end,std::min(1.0f,t+.015f));
        const float dx=after.x-before.x,dz=after.z-before.z;
        AddCube(out,{point.x,.075f,point.z},{.13f,.025f,1.35f},std::atan2(-dx,dz),
                {.85f,.83f,.73f,1});
    }
}

void AddBench(std::vector<Vertex>& out,float x,float z,float yaw) {
    AddCube(out,{x,.47f,z},{1.75f,.15f,.52f},yaw,{.42f,.27f,.15f,1});
    AddCube(out,{x,.72f,z-.21f},{1.75f,.48f,.13f},yaw,{.48f,.32f,.18f,1});
    for(float side:{-.68f,.68f}) {
        AddCube(out,{x+std::cos(yaw)*side,.24f,z+std::sin(yaw)*side},
                {.13f,.48f,.13f},yaw,{.20f,.22f,.21f,1});
    }
}
}

struct Game::Data {
    Player player;
    int activeCar{-1};
    float cameraYaw{};
    float cameraPitch{.40f};
    std::vector<Building> buildings;
    std::vector<Car> cars;
    std::vector<Pedestrian> pedestrians;
    std::vector<Tree> trees;
    std::vector<V3> parks;
    std::vector<RoadCurve> parkRoads;
    std::vector<GardenDetail> gardenDetails;
    uint32_t randomSeed{};

    float Random(float low,float high) {
        randomSeed=randomSeed*1664525u+1013904223u;
        const float t=static_cast<float>(randomSeed)/static_cast<float>(UINT32_MAX);
        return low+(high-low)*t;
    }

    bool HitsBuilding(float x,float z,float radius) const {
        for(const auto& b:buildings) {
            const float nx=std::clamp(x,b.x-b.width*.5f,b.x+b.width*.5f);
            const float nz=std::clamp(z,b.z-b.depth*.5f,b.z+b.depth*.5f);
            if((x-nx)*(x-nx)+(z-nz)*(z-nz)<radius*radius) return true;
        }
        return false;
    }

    Data() {
        randomSeed=GetTickCount();
        if(randomSeed==0) randomSeed=17;
        const Color colors[]{{.72f,.56f,.41f,1},{.64f,.68f,.70f,1},
                             {.79f,.74f,.59f,1},{.51f,.60f,.64f,1}};
        for(int gx=-4;gx<=4;++gx) for(int gz=-4;gz<=4;++gz) {
            const float x=gx*RoadSpacing+RoadSpacing*.5f,z=gz*RoadSpacing+RoadSpacing*.5f;
            if((gx==0&&gz==0)||(gx==0&&gz==-2)||(gx==2&&gz==1)||(gx==-3&&gz==0)) {
                parks.push_back({x,0,z}); continue;
            }
            const int district=std::max(std::abs(gx),std::abs(gz));
            const float h=district<=1?Random(23,45):district>=3?Random(9,22):Random(15,34);
            const float width=Random(13.5f,18.2f),depth=Random(13.5f,18.2f);
            buildings.push_back({x+Random(-1.2f,1.2f),z+Random(-1.2f,1.2f),h,width,depth,
                                 colors[static_cast<int>(Random(0,3.99f))]});
        }
        for(size_t parkIndex:{size_t{0},size_t{2}}) {
            const V3 park=parks[parkIndex];
            const bool reverse=parkIndex==2;
            const V3 start{park.x-19,0,park.z+(reverse?19.0f:-19.0f)};
            const V3 end{park.x+19,0,park.z+(reverse?-19.0f:19.0f)};
            const float dx=end.x-start.x,dz=end.z-start.z;
            const float length=std::hypot(dx,dz);
            const V3 normal{-dz/length,0,dx/length};
            const float bend=Random(4.0f,8.0f)*(reverse?-1.0f:1.0f);
            const V3 controlA{start.x+dx*.33f+normal.x*bend,0,
                              start.z+dz*.33f+normal.z*bend};
            const V3 controlB{start.x+dx*.67f-normal.x*bend*.72f,0,
                              start.z+dz*.67f-normal.z*bend*.72f};
            parkRoads.push_back({start,controlA,controlB,end,6.4f});
        }
        cars={{2,6,0,0,0,0,0,{.76f,.28f,.23f,1}},
              {7,-13,Pi,0,0,0,0,{.25f,.43f,.73f,1}},
              {20,5,Pi*.5f,0,0,0,0,{.88f,.71f,.24f,1}},
              {-20,-8,-Pi*.5f,0,0,0,0,{.29f,.61f,.44f,1}}};
        for(int road=-4;road<=4;++road) for(int segment=-4;segment<4;segment+=2) {
            const float mid=segment*RoadSpacing+RoadSpacing*.5f;
            const float side=(road+segment)%2==0?1.0f:-1.0f;
            trees.push_back({road*RoadSpacing+side*6.8f,mid,{.22f,.50f,.27f,1},
                             Random(.78f,1.22f),static_cast<int>(Random(0,2.99f))});
            trees.push_back({mid,road*RoadSpacing+side*6.8f,{.27f,.55f,.30f,1},
                             Random(.78f,1.22f),static_cast<int>(Random(0,2.99f))});
        }
        for(size_t parkIndex=0;parkIndex<parks.size();++parkIndex) {
            const V3 park=parks[parkIndex];
            const bool hasCurvedRoad=parkIndex==0||parkIndex==2;
            const std::array<V3,4> treeOffsets=hasCurvedRoad
                ?std::array<V3,4>{{{-8,0,0},{8,0,0},{0,0,-8},{0,0,8}}}
                :std::array<V3,4>{{{-7,0,-7},{-7,0,7},{7,0,-7},{7,0,7}}};
            const RoadCurve* road=hasCurvedRoad?&parkRoads[parkIndex==0?0:1]:nullptr;
            for(V3 offset:treeOffsets) {
                const float x=park.x+offset.x,z=park.z+offset.z;
                if(road&&DistanceToCurve(*road,x,z)<4.8f) continue;
                trees.push_back({x,z,{.30f,.60f,.33f,1},
                                 Random(.8f,1.25f),static_cast<int>(Random(0,2.99f))});
            }
            for(int i=0;i<18;++i) {
                const float x=park.x+Random(-7.5f,7.5f);
                const float z=park.z+Random(-7.5f,7.5f);
                if(road&&DistanceToCurve(*road,x,z)<4.2f) continue;
                const int style=static_cast<int>(Random(0,2.99f));
                const Color colors[]{
                    {.88f,.68f,.36f,1},{.85f,.42f,.34f,1},{.72f,.73f,.47f,1},
                    {.25f,.43f,.27f,1},{.32f,.50f,.30f,1}
                };
                const int color=style==0?static_cast<int>(Random(0,2.99f)):
                                3+static_cast<int>(Random(0,1.99f));
                gardenDetails.push_back({x,z,Random(.65f,1.2f),colors[color],style});
            }
        }
        const Color shirts[]{{.84f,.41f,.31f,1},{.33f,.55f,.75f,1},{.80f,.72f,.40f,1}};
        for(int i=0;i<12;++i) {
            Pedestrian p{};p.color=shirts[i%3];p.timer=Random(.5f,3.0f);
            if(i%2==0) {p.x=(i%4==0?-6.0f:6.0f)+Random(-4,4)*RoadSpacing;p.z=Random(-160,160);p.yaw=i%4==0?0:Pi;}
            else {p.x=Random(-160,160);p.z=(i%4==1?-6.0f:6.0f)+Random(-4,4)*RoadSpacing;p.yaw=i%4==1?-Pi*.5f:Pi*.5f;}
            pedestrians.push_back(p);
        }
    }
};

Game::Game():data_(new Data) {}
Game::~Game(){delete data_;}

void Game::Look(float deltaX,float deltaY) {
    Data& d=*data_;
    d.cameraYaw=std::remainder(d.cameraYaw+deltaX*.0035f,2.0f*Pi);
    d.cameraPitch=std::clamp(d.cameraPitch+deltaY*.0025f,-.08f,.72f);
}

void Game::ToggleVehicle() {
    Data& d=*data_;
    if(d.activeCar>=0) {
        Car& car=d.cars[static_cast<size_t>(d.activeCar)];
        d.player.x=car.x+std::cos(car.yaw)*2.5f;
        d.player.z=car.z+std::sin(car.yaw)*2.5f;
        d.player.yaw=car.yaw;
        car.speed=0;
        d.activeCar=-1;
        return;
    }
    float nearest=4.0f;
    for(size_t i=0;i<d.cars.size();++i) {
        const float distance=Distance(d.player.x,d.player.z,d.cars[i].x,d.cars[i].z);
        if(distance<nearest) {nearest=distance;d.activeCar=static_cast<int>(i);}
    }
}

void Game::Update(float dt,const bool* keys) {
    Data& d=*data_;
    Car* car=d.activeCar>=0?&d.cars[static_cast<size_t>(d.activeCar)]:nullptr;
    if(!car) {
        if(keys['D']) d.player.yaw+=2.4f*dt;
        if(keys['A']) d.player.yaw-=2.4f*dt;
        const float direction=(keys['W']?1.0f:0.0f)-(keys['S']?1.0f:0.0f);
        const float speed=keys[VK_SHIFT]?8.5f:5.2f;
        const float targetX=std::sin(d.player.yaw)*direction*speed;
        const float targetZ=-std::cos(d.player.yaw)*direction*speed;
        const float response=direction!=0?10.0f:14.0f;
        d.player.vx+=(targetX-d.player.vx)*std::min(1.0f,dt*response);
        d.player.vz+=(targetZ-d.player.vz)*std::min(1.0f,dt*response);
        const float nextX=d.player.x+d.player.vx*dt,nextZ=d.player.z+d.player.vz*dt;
        if(std::abs(nextX)<WorldLimit&&!d.HitsBuilding(nextX,d.player.z,.55f)) d.player.x=nextX;
        if(std::abs(nextZ)<WorldLimit&&!d.HitsBuilding(d.player.x,nextZ,.55f)) d.player.z=nextZ;
        const float movementSpeed=std::hypot(d.player.vx,d.player.vz);
        const float moving=movementSpeed>.25f?std::clamp(movementSpeed/4.5f,0.0f,1.0f):0.0f;
        d.player.walkBlend+=(moving-d.player.walkBlend)*std::min(1.0f,dt*8.0f);
        if(moving>0) d.player.walkPhase=std::fmod(d.player.walkPhase+dt*(7.0f+movementSpeed*.65f),2.0f*Pi);
    } else {
        const float throttle=(keys['W']?1.0f:0.0f)-(keys['S']?1.0f:0.0f);
        const float steer=(keys['D']?1.0f:0.0f)-(keys['A']?1.0f:0.0f);
        if(throttle>0) car->speed+=throttle*(car->speed<-.5f?24.0f:13.5f)*dt;
        else if(throttle<0) car->speed+=throttle*(car->speed>.5f?19.0f:7.5f)*dt;
        else car->speed*=std::exp(-.55f*dt);
        car->speed*=std::exp(-(keys[VK_SPACE]?3.2f:.025f*std::abs(car->speed))*dt);
        car->speed=std::clamp(car->speed,-9.0f,29.0f);
        const float speedRatio=std::min(std::abs(car->speed)/29.0f,1.0f);
        const float steeringTarget=steer*(1.0f-speedRatio*.22f);
        const float steeringResponse=steer!=0?8.0f:5.5f;
        car->steering+=(steeringTarget-car->steering)*std::min(1.0f,dt*steeringResponse);
        const float turnRate=car->steering*(.18f+speedRatio*.70f);
        const float rolling=std::min(std::abs(car->speed)*1.5f,1.0f);
        car->yaw+=turnRate*rolling*(car->speed>=0?1.0f:-1.0f)*dt;
        const float targetVx=std::sin(car->yaw)*car->speed;
        const float targetVz=-std::cos(car->yaw)*car->speed;
        const float velocityResponse=keys[VK_SPACE]?3.2f:7.0f;
        const float velocityBlend=std::min(1.0f,dt*velocityResponse);
        car->vx+=(targetVx-car->vx)*velocityBlend;
        car->vz+=(targetVz-car->vz)*velocityBlend;
        const float nextX=car->x+car->vx*dt;
        const float nextZ=car->z+car->vz*dt;
        bool collision=std::abs(nextX)>=WorldLimit||std::abs(nextZ)>=WorldLimit||d.HitsBuilding(nextX,nextZ,2.3f);
        for(size_t i=0;i<d.cars.size()&&!collision;++i)
            if(static_cast<int>(i)!=d.activeCar&&Distance(nextX,nextZ,d.cars[i].x,d.cars[i].z)<3.2f) collision=true;
        if(collision) {car->speed*=-.12f;car->vx=car->vz=0;}
        else {car->x=nextX;car->z=nextZ;}
        d.player.x=car->x;d.player.z=car->z;
    }
    for(Pedestrian& p:d.pedestrians) {
        p.timer-=dt;
        if(p.timer<=0) {p.yaw+=d.Random(-1.4f,1.4f);p.timer=d.Random(1,4);}
        const float nx=p.x+std::sin(p.yaw)*1.2f*dt,nz=p.z-std::cos(p.yaw)*1.2f*dt;
        if(std::abs(nx)>=WorldLimit-2||std::abs(nz)>=WorldLimit-2||d.HitsBuilding(nx,nz,.5f))
            p.yaw+=Pi+d.Random(-.7f,.7f);
        else {p.x=nx;p.z=nz;}
    }
}

RenderFrame Game::BuildFrame(uint32_t width,uint32_t height) const {
    const Data& d=*data_;
    RenderFrame frame;
    frame.vertices.reserve(120000);
    const int active=d.activeCar;
    const float fx=active>=0?d.cars[active].x:d.player.x;
    const float fz=active>=0?d.cars[active].z:d.player.z;
    const float yaw=(active>=0?d.cars[active].yaw:d.player.yaw)+d.cameraYaw;
    const V3 forward{std::sin(yaw),0,-std::cos(yaw)};
    const float speedRatio=active>=0?std::min(std::abs(d.cars[active].speed)/29.0f,1.0f):0.0f;
    const float cameraDistance=15.5f+speedRatio*3.5f;
    const V3 eye{fx-forward.x*cameraDistance,1.8f+cameraDistance*std::tan(d.cameraPitch),
                 fz-forward.z*cameraDistance};
    const V3 target{fx+forward.x*(4+speedRatio*3),1.6f,fz+forward.z*(4+speedRatio*3)};
    frame.viewProjection=Multiply(Perspective((62+speedRatio*5)*Pi/180.0f,
        static_cast<float>(width)/static_cast<float>(std::max(1u,height))),LookAt(eye,target));

    AddCube(frame.vertices,{0,-.18f,0},{360,.08f,360},0,{.30f,.49f,.29f,1});
    const Color road{.22f,.23f,.25f,1},sidewalk{.60f,.59f,.55f,1},white{.93f,.93f,.86f,1};
    for(int grid=-5;grid<=5;++grid) {
        const float p=grid*RoadSpacing;
        AddCube(frame.vertices,{p,-.055f,0},{10,.08f,360},0,road);
        AddCube(frame.vertices,{0,-.055f,p},{360,.08f,10},0,road);
        AddCube(frame.vertices,{p-5.7f,0,0},{1.4f,.1f,360},0,sidewalk);
        AddCube(frame.vertices,{p+5.7f,0,0},{1.4f,.1f,360},0,sidewalk);
        AddCube(frame.vertices,{0,0,p-5.7f},{360,.1f,1.4f},0,sidewalk);
        AddCube(frame.vertices,{0,0,p+5.7f},{360,.1f,1.4f},0,sidewalk);
        for(int mark=-160;mark<=160;mark+=16) {
            if(std::abs(mark-p)<7) continue;
            AddCube(frame.vertices,{p,.03f,static_cast<float>(mark)},{.18f,.025f,3.6f},0,white);
            AddCube(frame.vertices,{static_cast<float>(mark),.03f,p},{3.6f,.025f,.18f},0,white);
        }
    }
    for(int ix=-4;ix<=4;++ix) for(int iz=-4;iz<=4;++iz) {
        const float x=ix*RoadSpacing,z=iz*RoadSpacing;
        if(Distance(x,z,fx,fz)>105) continue;
        for(int stripe=-2;stripe<=2;++stripe) {
            for(float side:{-7.3f,7.3f}) {
                AddCube(frame.vertices,{x,.035f,z+side+stripe*.72f},{8.4f,.035f,.34f},0,white);
                AddCube(frame.vertices,{x+side+stripe*.72f,.035f,z},{.34f,.035f,8.4f},0,white);
            }
        }
        if((ix+iz)%2==0) {
            for(float sx:{-1.0f,1.0f}) for(float sz:{-1.0f,1.0f}) {
                const float lx=x+sx*6.8f,lz=z+sz*6.8f;
                AddCube(frame.vertices,{lx,2.0f,lz},{.16f,4.0f,.16f},0,{.20f,.22f,.23f,1});
                AddCube(frame.vertices,{lx-sx*.35f,4.0f,lz-sz*.35f},{.12f,.12f,.85f},-sx*sz*.35f,
                        {.20f,.22f,.23f,1});
                AddCube(frame.vertices,{lx-sx*.55f,3.98f,lz-sz*.55f},{.72f,.22f,.45f},0,
                        {1.0f,.82f,.47f,1});
            }
        }
    }
    for(size_t i=0;i<d.parks.size();++i) {
        const V3 park=d.parks[i];
        if(Distance(park.x,park.z,fx,fz)>145) continue;
        AddCube(frame.vertices,{park.x,-.005f,park.z},{18,.05f,18},0,{.29f,.53f,.30f,1});
        if(i==0||i==2) AddParkRoad(frame.vertices,d.parkRoads[i==0?0:1]);
        else {
            const V3 start{park.x-7,0,park.z-6},controlA{park.x-5,0,park.z+5};
            const V3 controlB{park.x+5,0,park.z-5},end{park.x+7,0,park.z+6};
            AddCurvedStrip(frame.vertices,start,controlA,controlB,end,1.15f,0,{.61f,.57f,.44f,1},.035f);
        }
        const RoadCurve* parkRoad=(i==0||i==2)?&d.parkRoads[i==0?0:1]:nullptr;
        if(!parkRoad||DistanceToCurve(*parkRoad,park.x-4.2f,park.z+5.0f)>4.4f)
            AddBench(frame.vertices,park.x-4.2f,park.z+5.0f,Pi*.5f);
        if(i==1||i==3) {
            AddCube(frame.vertices,{park.x+4.2f,.025f,park.z+3.8f},{3.6f,.06f,2.8f},0,
                    {.64f,.60f,.48f,1});
            AddCube(frame.vertices,{park.x+4.2f,.065f,park.z+3.8f},{3.25f,.055f,2.45f},0,
                    {.20f,.47f,.58f,1});
            AddCube(frame.vertices,{park.x+4.2f,.094f,park.z+3.8f},{2.5f,.018f,1.72f},0,
                    {.28f,.59f,.67f,1});
        }
    }
    for(const GardenDetail& detail:d.gardenDetails) {
        if(Distance(detail.x,detail.z,fx,fz)>100) continue;
        const float s=detail.scale;
        if(detail.style==0) {
            AddCube(frame.vertices,{detail.x,.16f*s,detail.z},{.07f*s,.30f*s,.07f*s},0,
                    {.27f,.43f,.24f,1});
            AddCube(frame.vertices,{detail.x,.34f*s,detail.z},{.28f*s,.20f*s,.28f*s},0,detail.color);
            AddCube(frame.vertices,{detail.x+.18f*s,.27f*s,detail.z-.12f*s},
                    {.14f*s,.14f*s,.14f*s},0,detail.color);
        } else if(detail.style==1) {
            AddCube(frame.vertices,{detail.x,.36f*s,detail.z},{.65f*s,.58f*s,.62f*s},0,detail.color);
            AddCube(frame.vertices,{detail.x-.32f*s,.27f*s,detail.z+.12f*s},
                    {.38f*s,.42f*s,.42f*s},0,{detail.color.r*.88f,detail.color.g*.94f,detail.color.b,1});
        } else {
            const Color stone{.43f,.45f,.40f,1};
            AddCube(frame.vertices,{detail.x,.19f*s,detail.z},{.48f*s,.34f*s,.40f*s},.18f,stone);
            AddCube(frame.vertices,{detail.x+.19f*s,.12f*s,detail.z-.12f*s},
                    {.24f*s,.22f*s,.26f*s},-.22f,detail.color);
        }
    }
    for(const Building& b:d.buildings) {
        if(Distance(b.x,b.z,fx,fz)>155) continue;
        AddCube(frame.vertices,{b.x,b.height*.5f,b.z},{b.width,b.height,b.depth},0,b.color);
        AddCube(frame.vertices,{b.x,b.height+.12f,b.z},{b.width+.4f,.24f,b.depth+.4f},0,{.33f,.36f,.37f,1});
        if(Distance(b.x,b.z,fx,fz)<85) {
            const Color trim{.83f,.78f,.67f,1};
            const float halfWidth=b.width*.5f,halfDepth=b.depth*.5f;
            for(float side:{-halfWidth+.25f,halfWidth-.25f}) {
                AddCube(frame.vertices,{b.x+side,b.height*.5f,b.z},{.28f,b.height,.28f},0,trim);
            }
            for(float side:{-halfDepth+.25f,halfDepth-.25f}) {
                AddCube(frame.vertices,{b.x,b.height*.5f,b.z+side},{.28f,b.height,.28f},0,trim);
            }
            for(float y=3.15f;y<b.height-1;y+=3.2f) {
                AddCube(frame.vertices,{b.x,y,b.z-halfDepth-.08f},{b.width+.16f,.12f,.18f},0,trim);
                AddCube(frame.vertices,{b.x,y,b.z+halfDepth+.08f},{b.width+.16f,.12f,.18f},0,trim);
                AddCube(frame.vertices,{b.x-halfWidth-.08f,y,b.z},{.18f,.12f,b.depth+.16f},0,trim);
                AddCube(frame.vertices,{b.x+halfWidth+.08f,y,b.z},{.18f,.12f,b.depth+.16f},0,trim);
            }
            int row=0;
            for(float y=2.0f;y<b.height-1.4f;y+=3.2f,++row) {
                int column=0;
                for(float offset:{-.30f*b.width,-.10f*b.width,.10f*b.width,.30f*b.width}) {
                    const Color glass=((row+column)%3==0)
                        ?Color{.34f,.57f,.65f,1}:Color{.24f,.43f,.53f,1};
                    AddWindow(frame.vertices,b.x+offset,y,b.z-halfDepth-.06f,false,glass);
                    AddWindow(frame.vertices,b.x+offset,y,b.z+halfDepth+.06f,false,glass);
                    AddWindow(frame.vertices,b.x-halfWidth-.06f,y,b.z+offset*b.depth/b.width,true,glass);
                    AddWindow(frame.vertices,b.x+halfWidth+.06f,y,b.z+offset*b.depth/b.width,true,glass);
                    ++column;
                }
            }
            AddCube(frame.vertices,{b.x,1.12f,b.z-halfDepth-.12f},{1.7f,2.1f,.12f},0,{.31f,.23f,.17f,1});
            AddCube(frame.vertices,{b.x,2.17f,b.z-halfDepth-.20f},{1.35f,.08f,.06f},0,{.85f,.68f,.40f,1});
            AddCube(frame.vertices,{b.x,b.height+.42f,b.z},{5.0f,.55f,3.6f},0,{.46f,.49f,.49f,1});
            AddCube(frame.vertices,{b.x+3.1f,b.height+.35f,b.z+2.4f},{1.5f,.38f,1.1f},0,{.40f,.43f,.44f,1});
        }
    }
    for(const Tree& tree:d.trees) {
        if(Distance(tree.x,tree.z,fx,fz)>100) continue;
        const float s=tree.scale;
        AddCube(frame.vertices,{tree.x,1.0f*s,tree.z},{.44f*s,2.0f*s,.44f*s},0,{.39f,.28f,.18f,1});
        if(tree.style==0) {
            AddCube(frame.vertices,{tree.x,2.15f*s,tree.z},{2.65f*s,2.15f*s,2.65f*s},0,tree.color);
            AddCube(frame.vertices,{tree.x,3.45f*s,tree.z},{2.08f*s,1.90f*s,2.08f*s},0,
                    {tree.color.r*.90f,tree.color.g*1.04f,tree.color.b*.88f,1});
            AddCube(frame.vertices,{tree.x,4.50f*s,tree.z},{1.36f*s,1.30f*s,1.36f*s},0,
                    {tree.color.r*1.04f,tree.color.g*1.08f,tree.color.b*.94f,1});
        } else if(tree.style==1) {
            AddCube(frame.vertices,{tree.x,2.25f*s,tree.z},{3.0f*s,2.15f*s,3.0f*s},.2f,tree.color);
            AddCube(frame.vertices,{tree.x,3.55f*s,tree.z},{2.05f*s,1.75f*s,2.05f*s},-.16f,
                    {tree.color.r*.90f,tree.color.g*1.05f,tree.color.b*.90f,1});
        } else {
            AddCube(frame.vertices,{tree.x,2.30f*s,tree.z},{2.2f*s,2.55f*s,2.2f*s},.12f,tree.color);
            AddCube(frame.vertices,{tree.x,3.85f*s,tree.z},{1.48f*s,1.75f*s,1.48f*s},-.1f,
                    {tree.color.r*.91f,tree.color.g*1.06f,tree.color.b*.92f,1});
        }
    }
    for(const Pedestrian& p:d.pedestrians) {
        if(Distance(p.x,p.z,fx,fz)>145) continue;
        AddCube(frame.vertices,{p.x,.84f,p.z},{.52f,.78f,.38f},0,p.color);
        AddCube(frame.vertices,{p.x,1.52f,p.z},{.44f,.44f,.44f},0,{.86f,.72f,.59f,1});
        AddCube(frame.vertices,{p.x,.28f,p.z},{.42f,.52f,.24f},0,{.19f,.20f,.24f,1});
    }
    for(const Car& car:d.cars) {
        if(Distance(car.x,car.z,fx,fz)>145) continue;
        AddCube(frame.vertices,{car.x,.58f,car.z},{2.15f,.78f,4.2f},car.yaw,car.color);
        AddCube(frame.vertices,{car.x,1.15f,car.z},{1.62f,.68f,2.15f},car.yaw,{.24f,.36f,.42f,1});
        AddCarPart(frame.vertices,car,0,1.18f,1.18f,{1.27f,.43f,.08f},{.43f,.68f,.75f,1});
        AddCarPart(frame.vertices,car,0,-1.18f,1.18f,{1.20f,.38f,.08f},{.31f,.49f,.57f,1});
        for(float side:{-.84f,.84f})
            AddCarPart(frame.vertices,car,side,0,1.16f,{.08f,.39f,1.3f},{.36f,.59f,.67f,1});
        AddCarPart(frame.vertices,car,0,2.12f,.48f,{.92f,.22f,.12f},{.12f,.14f,.15f,1});
        AddCarPart(frame.vertices,car,0,2.13f,.29f,{1.75f,.16f,.18f},{.38f,.39f,.39f,1});
        AddCarPart(frame.vertices,car,0,-2.13f,.29f,{1.75f,.16f,.18f},{.38f,.39f,.39f,1});
        for(float side:{-.70f,.70f}) {
            AddCarPart(frame.vertices,car,side,2.06f,.66f,{.38f,.22f,.12f},{1.0f,.84f,.50f,1});
            AddCarPart(frame.vertices,car,side,-2.06f,.66f,{.38f,.22f,.12f},{.82f,.12f,.08f,1});
        }
        for(float front:{-1.25f,1.25f}) for(float side:{-1.0f,1.0f}) {
            const float x=car.x+std::sin(car.yaw)*front+std::cos(car.yaw)*side*1.05f;
            const float z=car.z-std::cos(car.yaw)*front+std::sin(car.yaw)*side*1.05f;
            AddCube(frame.vertices,{x,.28f,z},{.32f,.48f,.78f},car.yaw,{.12f,.13f,.14f,1});
        }
    }
    if(active<0) AddAvatar(frame.vertices,d.player);
    frame.worldVertexCount=static_cast<uint32_t>(frame.vertices.size());
    const float px=active>=0?d.cars[active].x:d.player.x;
    const float pz=active>=0?d.cars[active].z:d.player.z;
    const float mapHeight=.205f;
    const float mapWidth=mapHeight*static_cast<float>(height)/static_cast<float>(std::max(1u,width));
    constexpr float mapLeft=.027f;
    constexpr float mapTop=.738f;
    AddHudRect(frame.vertices,mapLeft-.009f,mapTop-.032f,mapLeft+mapWidth+.009f,.962f,{.035f,.047f,.057f,1});
    AddHudRect(frame.vertices,mapLeft-.009f,mapTop-.032f,mapLeft+mapWidth+.009f,mapTop-.027f,{.34f,.74f,.72f,1});
    AddHudText(frame.vertices,mapLeft,mapTop-.023f,.0017f,"VRIJSTAD",{.86f,.91f,.86f,1});
    AddHudRect(frame.vertices,mapLeft,mapTop,mapLeft+mapWidth,mapTop+mapHeight,{.22f,.39f,.30f,1});
    const auto mapPoint=[=](float x,float z) {
        return std::array<float,2>{
            mapLeft+(x/WorldLimit*.5f+.5f)*mapWidth,
            mapTop+(z/WorldLimit*.5f+.5f)*mapHeight
        };
    };
    const Color mapRoad{.14f,.20f,.21f,1};
    const float roadWidth=mapWidth*10.0f/(WorldLimit*2.0f);
    const float roadHeight=mapHeight*10.0f/(WorldLimit*2.0f);
    for(int grid=-4;grid<=4;++grid) {
        const auto point=mapPoint(grid*RoadSpacing,0);
        AddHudRect(frame.vertices,point[0]-roadWidth*.5f,mapTop,point[0]+roadWidth*.5f,mapTop+mapHeight,mapRoad);
        const auto horizontal=mapPoint(0,grid*RoadSpacing);
        AddHudRect(frame.vertices,mapLeft,horizontal[1]-roadHeight*.5f,mapLeft+mapWidth,
                   horizontal[1]+roadHeight*.5f,mapRoad);
    }
    for(size_t i=0;i<d.parks.size();++i) {
        const V3 park=d.parks[i];
        const auto point=mapPoint(park.x,park.z);
        AddHudRect(frame.vertices,point[0]-.004f,point[1]-.0025f,point[0]+.004f,point[1]+.0025f,
                   {.38f,.62f,.34f,1});
        RoadCurve path{};
        float width=1.15f;
        Color pathColor{.64f,.60f,.47f,1};
        if(i==0||i==2) {
            path=d.parkRoads[i==0?0:1];
            width=path.width;
            pathColor=mapRoad;
        } else {
            path.start={park.x-7,0,park.z-6};
            path.controlA={park.x-5+(i==1?2.0f:-2.0f),0,park.z+5};
            path.controlB={park.x+5+(i==1?-2.0f:2.0f),0,park.z-5};
            path.end={park.x+7,0,park.z+6};
        }
        float previousT=0;
        V3 previousPoint=BezierPoint(path.start,path.controlA,path.controlB,path.end,previousT);
        for(int segment=1;segment<=24;++segment) {
            const float t=static_cast<float>(segment)/24.0f;
            const V3 currentPoint=BezierPoint(path.start,path.controlA,path.controlB,path.end,t);
            const auto a=mapPoint(previousPoint.x,previousPoint.z);
            const auto b=mapPoint(currentPoint.x,currentPoint.z);
            AddHudSegment(frame.vertices,a[0],a[1],b[0],b[1],mapWidth,mapHeight,
                          mapHeight*width/(WorldLimit*2.0f),pathColor);
            previousPoint=currentPoint;
        }
    }
    for(size_t i=0;i<d.cars.size();++i) {
        const auto point=mapPoint(d.cars[i].x,d.cars[i].z);
        const float radius=static_cast<int>(i)==active ? .0035f : .0025f;
        AddHudRect(frame.vertices,point[0]-radius,point[1]-radius,point[0]+radius,point[1]+radius,
                   static_cast<int>(i)==active?Color{.34f,.78f,1,1}:Color{.94f,.65f,.30f,1});
    }
    const auto playerMap=mapPoint(std::clamp(px,-WorldLimit,WorldLimit),
                                  std::clamp(pz,-WorldLimit,WorldLimit));
    const float mapX=playerMap[0],mapY=playerMap[1];
    AddHudRect(frame.vertices,mapX-.006f,mapY-.006f,mapX+.006f,mapY+.006f,{.035f,.07f,.09f,1});
    const float heading=active>=0?d.cars[active].yaw:d.player.yaw;
    const float dirX=std::sin(heading),dirY=-std::cos(heading);
    const float sideX=-dirY*.0048f,sideY=dirX*.0048f;
    AddHudTriangle(frame.vertices,mapX+dirX*.011f,mapY+dirY*.011f,
                   mapX-dirX*.006f+sideX,mapY-dirY*.006f+sideY,
                   mapX-dirX*.006f-sideX,mapY-dirY*.006f-sideY,{.035f,.07f,.09f,1});
    AddHudTriangle(frame.vertices,mapX+dirX*.008f,mapY+dirY*.008f,
                   mapX-dirX*.004f+sideX*.65f,mapY-dirY*.004f+sideY*.65f,
                   mapX-dirX*.004f-sideX*.65f,mapY-dirY*.004f-sideY*.65f,{.39f,.83f,1,1});
    AddHudTriangle(frame.vertices,mapLeft+mapWidth-.009f,mapTop-.025f,
                   mapLeft+mapWidth-.013f,mapTop-.015f,mapLeft+mapWidth-.005f,mapTop-.015f,
                   {.92f,.91f,.79f,1});

    AddHudRect(frame.vertices,.758f,.802f,.978f,.968f,{.035f,.047f,.057f,1});
    AddHudRect(frame.vertices,.758f,.802f,.978f,.807f,{.34f,.74f,.72f,1});
    const float hudSpeedRatio=active>=0?std::clamp(std::abs(d.cars[active].speed)/29.0f,0.0f,1.0f):0.0f;
    const Color speedColor=active>=0&&d.cars[active].speed<0
        ?Color{.88f,.30f,.22f,1}
        :hudSpeedRatio>.78f?Color{1.0f,.65f,.27f,1}:Color{.32f,.75f,.72f,1};
    if(active>=0) {
        AddHudText(frame.vertices,.779f,.815f,.00165f,"VEHICLE",{.66f,.78f,.76f,1});
        AddHudRect(frame.vertices,.781f,.856f,.827f,.884f,{.12f,.16f,.18f,1});
        AddHudRect(frame.vertices,.789f,.867f,.819f,.879f,{.72f,.78f,.74f,1});
        AddHudRect(frame.vertices,.794f,.857f,.814f,.869f,{.48f,.64f,.65f,1});
        AddHudRect(frame.vertices,.790f,.878f,.797f,.885f,{.035f,.045f,.05f,1});
        AddHudRect(frame.vertices,.812f,.878f,.819f,.885f,{.035f,.045f,.05f,1});
        const int displayedSpeed=static_cast<int>(std::lround(std::abs(d.cars[active].speed)*3.6f));
        const std::string speedText=std::to_string(displayedSpeed);
        AddHudText(frame.vertices,.839f,.834f,.0038f,speedText.c_str(),{.93f,.96f,.91f,1});
        AddHudText(frame.vertices,.929f,.858f,.00155f,"KM/H",{.60f,.73f,.71f,1});
        if(d.cars[active].speed<-.2f)
            AddHudText(frame.vertices,.918f,.815f,.0014f,"REV",{.93f,.53f,.39f,1});
        else
            AddHudText(frame.vertices,.912f,.815f,.0014f,"DRIVE",{.59f,.79f,.69f,1});
    } else {
        const float pace=std::clamp(std::hypot(d.player.vx,d.player.vz)/8.5f,0.0f,1.0f);
        AddHudText(frame.vertices,.779f,.815f,.00165f,"ON FOOT",{.66f,.78f,.76f,1});
        AddHudRect(frame.vertices,.781f,.856f,.827f,.884f,{.12f,.16f,.18f,1});
        AddHudRect(frame.vertices,.790f,.856f,.818f,.866f,{.83f,.73f,.57f,1});
        AddHudRect(frame.vertices,.794f,.866f,.814f,.881f,{.38f,.70f,.86f,1});
        AddHudRect(frame.vertices,.788f,.865f,.794f,.872f,{.38f,.70f,.86f,1});
        AddHudRect(frame.vertices,.814f,.865f,.820f,.872f,{.38f,.70f,.86f,1});
        AddHudText(frame.vertices,.842f,.855f,.00165f,"PACE",{.76f,.85f,.81f,1});
        if(pace>.8f) AddHudText(frame.vertices,.918f,.855f,.00135f,"RUN",{.76f,.85f,.81f,1});
        else AddHudText(frame.vertices,.918f,.855f,.00135f,"WALK",{.76f,.85f,.81f,1});
    }
    constexpr float barLeft=.781f,barRight=.955f;
    AddHudRect(frame.vertices,barLeft,.914f,barRight,.925f,{.12f,.16f,.18f,1});
    const float meter=active>=0?hudSpeedRatio:std::clamp(std::hypot(d.player.vx,d.player.vz)/8.5f,0.0f,1.0f);
    if(meter>.005f)
        AddHudRect(frame.vertices,barLeft,.914f,barLeft+(barRight-barLeft)*meter,.925f,
                   active>=0?speedColor:Color{.34f,.70f,.61f,1});
    AddHudText(frame.vertices,.781f,.936f,.00135f,
               active>=0?"E EXIT VEHICLE":"E ENTER VEHICLE",{.70f,.79f,.75f,1});
    return frame;
}

}
