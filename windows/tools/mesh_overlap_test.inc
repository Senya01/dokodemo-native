// Cover all four scanline remainders with a white tint, a coloured tint
// and highlights. Constant UVs hit texel centres inside or beyond the tile.
// Each pair of triangles must leave exactly one layer over every sample.
void CheckTextureRows() {
    using Face=std::array<PokepiVertex,3>;
    constexpr unsigned pitch=512, frame=pitch*height*4, left=53, top=94;
    const PokepiTexture tile{2,2,{20,40,60,0, 80,120,160,1, 96,128,64,254, 250,42,110,255}};
    std::vector<uint8_t> vram(frame*2+frame/2);
    for(unsigned size=13;size<=16;++size) for(unsigned wrap=0;wrap<4;++wrap)
    for(unsigned corner=0;corner<4;++corner) for(bool white:{false,true}) for(bool shine:{false,true}) {
        const unsigned texel=4*(corner^wrap);
        const uint32_t color=white?0xffffffffu:0xff816040u;
        const unsigned alpha=tile.pixels[texel+3];
        const auto vertex=[&](unsigned x,unsigned y) {
            PokepiVertex p{{(float(x)-240.f)/240.f,(136.f-float(y))/136.f,-1.f,1.f},
                           corner&1?1.25f:-.25f,corner&2?1.25f:-.25f,color};
            if(shine) p.specular={14.5f,18.75f,180.25f};
            return p;
        };
        std::fill_n(vram.begin(),frame,0x53);
        std::fill(vram.begin()+2*frame,vram.end(),0);
        const auto a=vertex(left,top),b=vertex(left+size,top);
        const auto c=vertex(left+size,top+7),d=vertex(left,top+7);
        for(const auto& face:{Face{a,b,c},Face{a,c,d}})
            check(DrawPokepiTriangle(face,&tile,wrap,true,vram,0),"Textured row draw failed");
        for(unsigned y=top-1;y<=top+7;++y) for(unsigned x=left-1;x<=left+size;++x) {
            const bool inside=y>=top && y<top+7 && x>=left && x<left+size;
            const unsigned pos=y*pitch+x;
            const unsigned highlight[]{14,18,180};
            for(unsigned channel=0;channel<3;++channel) {
                const auto tint=(color>>(8*channel))&255;
                const auto base=(tint*tile.pixels[texel+channel]+127)/255;
                const auto src=(std::min)(255u,base+(shine?highlight[channel]:0u));
                const auto target=inside?(src*alpha+0x53*(255-alpha)+127)/255:0x53;
                check(vram[4*pos+channel]==target,"A textured row changed tint or coverage");
            }
            const auto z=inside && alpha ? 255u:0u;
            check(vram[4*pos+3]==0x53 && vram[2*frame+2*pos]==z && vram[2*frame+2*pos+1]==z,
                  "Textured row wrote destination alpha or incorrect depth");
        }
    }
}

// A constant-colour square has a closed-form result at every pixel. Changing
// the diagonal, order or winding must not change its coverage or mix twice.
void CheckMeshOverlap() {
    CheckTextureRows();
    using Face=std::array<PokepiVertex,3>;
    constexpr unsigned pitch=512,pixels=pitch*height,frame=4*pixels;
    constexpr int side=64;
    struct Position { int left,top,shift; };
    constexpr Position positions[]={{208,104,0},{208,104,1},{-13,43,0},{449,94,0},{111,-29,0},{267,249,0}};
    unsigned cases=0,comparisons=0,covered=0;
    std::array<unsigned,6> samples{};
    for(unsigned front:{0u,frame}) for(unsigned alpha:{0u,1u,32u,64u,127u,128u,191u,254u,255u})
    for(unsigned location=0;location<samples.size();++location) for(unsigned shape=0;shape<16;++shape) {
        const auto [left,top,shift]=positions[location];
        std::vector<uint8_t> vram(10*pixels,0x71);
        std::fill(vram.begin()+2*frame,vram.end(),0);
        std::vector<uint8_t> expected=vram;
        auto draw=[&](uint32_t color,float z,bool textured) {
            PokepiTexture tile{1,1,{uint8_t(color),uint8_t(color>>8),uint8_t(color>>16),uint8_t(color>>24)}};
            auto at=[&](int i) {
                i=(i+(shape&1))%4;
                const float x=float(left+(i==1 || i==2?side:0)-240)+shift*.5f;
                const float y=float(top+(i>=2?side:0)-136)+shift*.5f;
                return PokepiVertex{{x/240.f,-y/136.f,z,1.f},.5f,.5f,textured?0xffffffffu:color};
            };
            Face a{at(0),at(1),at(2)},b{at(2),at(3),at(0)};
            if(shape&2) std::swap(a[0],a[1]);
            if(shape&4) std::swap(b[1],b[2]);
            if(shape&8) std::swap(a,b);
            for(const auto& face:{a,b})
                check(DrawPokepiTriangle(face,textured?&tile:nullptr,0,true,vram,front),"Overlap draw failed");
        };
        auto layer=[&](uint32_t color,float z,bool textured,unsigned depth,bool visible) {
            draw(color,z,textured);
            const unsigned opacity=color>>24;
            // Top and left include samples exactly at half pixels. Bottom and
            // right exclude them, so the two placements cover the same cells.
            if(opacity && visible) for(int y=top;y<top+side;++y) for(int x=left;x<left+side;++x) {
                if(x<0 || y<0 || x>=int(width) || y>=int(height)) continue;
                if(depth==16384) { ++covered; ++samples[location]; }
                const auto p=pitch*y+x;
                for(unsigned channel=0;channel<3;++channel) {
                    const auto src=uint8_t(color>>(8*channel));
                    auto& dst=expected[front+4*p+channel];
                    dst=uint8_t((src*opacity+dst*(255-opacity)+127)/255);
                }
                expected[2*frame+2*p]=uint8_t(depth);
                expected[2*frame+2*p+1]=uint8_t(depth>>8);
            }
            if(expected!=vram) {
                const auto offset=std::mismatch(expected.begin(),expected.end(),vram.begin()).first-expected.begin();
                std::cerr<<"Overlap mismatch front="<<front<<" alpha="<<alpha<<" half="<<shift
                         <<" left="<<left<<" top="<<top<<" shape="<<shape<<" z="<<depth<<" byte="<<offset<<" expected="<<int(expected[offset])
                         <<" observed="<<int(vram[offset])<<'\n';
                throw std::runtime_error("Coverage, alpha or depth changed across a seam");
            }
            ++comparisons;
        };
        layer(0xff5a3c1f,.5f,false,16384,true);
        layer((alpha<<24)|0x00fa8012,0,true,32768,true);
        layer(0xc023abef,.25f,false,24576,alpha==0);
        layer(0x6081f34a,-.5f,false,49151,true);
        ++cases;
    }
    for(unsigned i=0;i<samples.size();++i)
        std::cout<<"Mesh overlap region "<<i<<" pixels "<<samples[i]<<'\n';
    std::cout<<"Mesh overlap squares "<<cases<<" surfaces "<<comparisons<<" pixels "<<covered<<'\n';
}
