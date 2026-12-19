// Offline cosine-weighted visibility bake for the KurumaSim vertex colour channel.
// cl /O2 /EHsc /openmp /std:c++17 tsukuba_ao.cpp
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <vector>
using namespace std;
struct Vec {
    float x,y,z;
    float operator[](int i) const {return i==0?x:i==1?y:z;}
    Vec operator+(Vec b)const{return {x+b.x,y+b.y,z+b.z};}
    Vec operator-(Vec b)const{return {x-b.x,y-b.y,z-b.z};}
    Vec operator*(float b)const{return {x*b,y*b,z*b};}
    float dot(Vec b)const{return x*b.x+y*b.y+z*b.z;}
    Vec cross(Vec b)const{return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x};}
    Vec unit()const{return *this*(1.f/sqrtf(dot(*this)));}
};
struct Tri { Vec a,b,c; };
struct Node { float lo[3],hi[3]; int first,end,left=-1,right=-1; };
vector<Tri> tris;
vector<Node> nodes;
int build(int a,int b){
    Node n={{1e5,1e5,1e5},{-1e5,-1e5,-1e5},a,b};
    for(int i=a;i<b;i++) for(auto p:{tris[i].a,tris[i].b,tris[i].c})
        for(int k=0;k<3;k++){
            n.lo[k]=min(n.lo[k],p[k]-.001f);
            n.hi[k]=max(n.hi[k],p[k]+.001f);
        }
    if(b-a>6){
        int k=0;
        for(int j=1;j<3;j++) if(n.hi[j]-n.lo[j]>n.hi[k]-n.lo[k]) k=j;
        int m=(a+b)/2;
        nth_element(tris.begin()+a,tris.begin()+m,tris.begin()+b,[k](const Tri& x,const Tri& y){
            return x.a[k]+x.b[k]+x.c[k]<y.a[k]+y.b[k]+y.c[k];
        });
        n.left=build(a,m);
        n.right=build(m,b);
    }
    nodes.push_back(n);
    return int(nodes.size())-1;
}
float trace(int id,Vec o,Vec d,Vec inv,float limit){
    const Node& n=nodes[id];
    float nearT=0,farT=limit;
    for(int k=0;k<3;k++){
        float a=(n.lo[k]-o[k])*inv[k],b=(n.hi[k]-o[k])*inv[k];
        nearT=max(nearT,min(a,b));
        farT=min(farT,max(a,b));
        if(nearT>farT)return limit;
    }
    if(n.left>=0)return trace(n.right,o,d,inv,trace(n.left,o,d,inv,limit));
    for(int i=n.first;i<n.end;i++){
        const auto& t=tris[i];
        Vec e=t.b-t.a,f=t.c-t.a,h=d.cross(f),s=o-t.a;
        float det=e.dot(h);
        if(abs(det)<1e-7f)continue;
        float u=s.dot(h)/det;
        if(u<0||u>1)continue;
        Vec q=s.cross(e);
        float v=d.dot(q)/det;
        if(v<0||u+v>1)continue;
        float z=f.dot(q)/det;
        if(z>.008f)limit=min(limit,z);
    }
    return limit;
}
int main(int argc,char** argv){
    if(argc!=3)return 1;
    ifstream in(argv[1],ios::binary);
    int count=0,size=0;
    in.read((char*)&count,4).read((char*)&size,4);
    if(!in||count<=0||size<=0)return 2;
    tris.resize(count);
    vector<array<Vec,2>> vertices(size);
    in.read((char*)tris.data(),36LL*count).read((char*)vertices.data(),24LL*size);
    if(!in)return 3;
    int root=build(0,count);
    vector<float> result(size);
    constexpr int samples=48;
    Vec directions[samples];
    for(int j=0;j<samples;j++){
        float r=(j+.5f)/samples,phi=j*2.39996323f;
        directions[j]={sqrtf(r)*cosf(phi),sqrtf(r)*sinf(phi),sqrtf(1-r)};
    }
    #pragma omp parallel for schedule(dynamic,128) num_threads(6)
    for(int i=0;i<size;i++){
        auto n=vertices[i][1].unit(),o=vertices[i][0]+n*.032f;
        Vec x=n.cross(abs(n.y)<.9f?Vec{0,1,0}:Vec{1,0,0}).unit(),y=n.cross(x);
        float sum=0;
        for(auto a:directions){
            Vec d=x*a.x+y*a.y+n*a.z;
            Vec inv={1/d.x,1/d.y,1/d.z};
            float dist=trace(root,o,d,inv,6);
            sum+=(1-dist/6)/(1+.32f*dist);
        }
        result[i]=max(.09f,1-sum/samples);
    }
    ofstream out(argv[2],ios::binary);
    out.write((char*)result.data(),4LL*size);
    return out?0:4;
}
