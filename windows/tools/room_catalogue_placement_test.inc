// Isolate 3569 and the model manager. Delivery and the outing dialogue have
// their own routes. No game session uses the candidate RNG seeds below.
namespace gift_catalogue_checks {
using namespace dokodemo::gameplay;
using dokodemo::recovered::RngNativeOwner;
using Bytes = std::vector<std::uint8_t>;
using Path = std::filesystem::path;
constexpr unsigned date = 0x261119;
constexpr unsigned integer = 0x20000000u;

Bytes ReadAsset(const Path& file) {
    std::ifstream input(file,std::ios::binary);
    if (!input) throw std::runtime_error("Missing gift asset " + file.filename().string());
    return Bytes(std::istreambuf_iterator<char>(input),{});
}

unsigned Number(const Bytes& data,std::size_t offset,unsigned size) {
    unsigned n=0;
    for (unsigned i=0;i<size;++i) n |= unsigned(data.at(offset+i)) << (8*i);
    return n;
}

void FillCatalogue(RoomInventory& inventory,const Path& media) {
    // The verified ROT7 tail has 170 records, followed by the four-byte
    // inline text fallback. Keep the two original template strings intact
    // so the save comparison also covers variable-length CP932 storage.
    const auto source=ReadAsset(media/"toro-outings.bin");
    constexpr unsigned records_size=17226;
    Require(source.size()>=records_size+8 && Number(source,0,4)==0x37544f52,"Expected ROT7 outing data");
    auto at=source.size()-4-records_size;
    Require(dokodemo::core::sha256_hex(source.data()+at,records_size)==
            "f7638c1b55b1c0be1ef2ddd1f1a02b368df1b000b25f3480f7f7429fe0ecceb2",
            "The original outing gift catalogue changed");
    const auto text=[&](bool optional) {
        const auto n=Number(source,at,2);
        at+=2;
        if (optional && n==0xffff) return std::string{};
        Require(n<=512 && at+n<=source.size()-4,"Invalid outing gift string");
        std::string value(reinterpret_cast<const char*>(source.data()+at),n);
        at+=n;
        return value;
    };
    for (int id=0;id<RoomInventory::slot_count;++id) {
        const auto property=source.at(at+9);
        at+=10;
        auto name=text(false);
        auto description=text(false);
        text(true);
        // Keep catalogue IDs distinct from the inventory slot on every route.
        inventory.StoreOutingGift(RoomInventory::slot_count-1-id,unsigned(id),property,date,
                                  std::move(name),std::move(description));
    }
    Require(at==source.size()-4 && inventory.count()==170,"Incomplete outing gift inventory");
}

void CheckInventoryCaptions(const Path& assets,const RoomInventory& catalogue,
                            const dokodemo::recovered::PackageView& font) {
    std::string error;
    RoomInventoryRenderer renderer;
    RoomInventory opening;
    if (!renderer.Load(assets/"inventory",error) || !opening.Load(assets,error))
        throw std::runtime_error(error);
    NicknameEditor nickname;
    nickname.Open(3,0); // supplied four-unit name
    std::array<RoomInventoryItem,3> rows{};
    float widest_opening=0,widest_title=0;
    for (unsigned actor=0;actor<5;++actor) for (unsigned choice=0;choice<5;++choice) {
        const auto* item=opening.slot_item(opening.AwardGiftOnDate(actor,choice,nickname.text(),date));
        Require(item!=nullptr,"Missing opening gift");
        const auto width=MeasureUiText(item->name,font);
        if (width>widest_opening) { widest_opening=width; rows[2]=*item; }
    }
    const auto entry=[&](int id) -> const RoomInventoryItem& {
        return *catalogue.slot_item(RoomInventory::slot_count-1-id);
    };
    const auto& word=entry(29).name; // eight double-byte units in the supplied catalogue
    const auto expanded=[&](int id) {
        auto item=entry(id);
        for (auto* field:{&item.name,&item.description}) {
            const auto at=field->find("$_WORD");
            if (at!=std::string::npos) field->replace(at,6,word);
        }
        return item;
    };
    for (int id=0;id<RoomInventory::slot_count;++id) {
        auto item=expanded(id);
        const auto width=MeasureUiText(item.name,font);
        if (width>widest_title) { widest_title=width; rows[0]=std::move(item); }
    }
    rows[1]=expanded(rows[0].id==59?49:59); // 33-unit description
    std::cout<<"Inventory opening max="<<widest_opening<<" catalogue max="<<widest_title
             <<" id="<<rows[0].id<<" long description id="<<rows[1].id<<'\n';

    // Suppress only the chosen row's two strings. Date, status, icon and
    // neighbours stay identical so every changed pixel belongs to that row.
    const auto draw=[&](int omit,bool two=false,int selected=0,bool rest=true) {
        RoomInventory bag;
        if (!bag.Load(assets,error)) throw std::runtime_error(error);
        for (int i=0;i<3;++i) {
            if (two && i==1) continue; // same last gift one row higher
            const auto& item=rows[i];
            bag.StoreOutingGift(i,unsigned(item.id),item.fields[3]&0x0fffffffu,date,
                                i==omit?"":item.name,i==omit?"":item.description);
        }
        bag.Open(selected,0);
        if (rest) {
            bag.Step(0);
            Require(bag.list_ready() && bag.selection()==unsigned(selected) && bag.scroll_offset()==0,
                    "Expected the settled inventory list");
        }
        Bytes frame(4*512*272);
        Require(renderer.Draw(bag,font,frame,0),"Inventory caption frame");
        return frame;
    };
    const auto full=draw(-1);
    Require(full==draw(-1,false,0,false),"Inventory changed after its opening gate");
    const auto two=draw(-1,true), bottom=draw(-1,false,2);
    // Compare the fully opaque centres of MOCHIMONO textures 10 and 11
    // against the unobstructed two-item menu. Ignore the backing colour.
    const auto matched=[&](const Bytes& view,int dx,int dy) {
        unsigned pixels=0;
        for (int left:{324,402}) for (int y=248;y<259;++y) for (int x=left+5;x<left+16;++x) {
            const int p=4*(512*y+x);
            pixels+=std::equal(two.data()+p,two.data()+p+3,view.data()+p+4*(512*dy+dx));
        }
        return pixels;
    };
    const auto visible=matched(full,4,6), selected=matched(bottom,4,6);
    std::cout<<"Settled inventory footer original="<<matched(full,0,0)
             <<" adjusted="<<visible<<" bottom="<<selected<<"/242\n";
    for (int y=232;y<249;++y) {
        const int p=4*(512*y+354);
        Require(std::equal(full.data()+p,full.data()+p+4*98,two.data()+p-4*512*62),
                "Inventory footer covered the third status");
    }
    Require(visible==242 && selected==242,"Inventory footer buttons obscured");
    for (int i=0;i<3;++i) {
        const auto bare=draw(i);
        unsigned title=0,description=0,spill=0;
        for (int y=75;y<261;++y) for (int x=0;x<480;++x) {
            const int p=4*(y*512+x), local=y-i*62;
            if (std::equal(full.data()+p,full.data()+p+3,bare.data()+p)) continue;
            if (x>=118 && x<377 && local>=81 && local<97) ++title;
            else if (x>=118 && x<347 && local>=102 && local<131) ++description;
            else ++spill;
        }
        std::cout<<"Inventory row "<<i<<" title="<<title<<" description="<<description
                 <<" outside="<<spill<<'\n';
        Require(title && description && !spill,"Inventory caption missing or outside its row");
    }
    // Both 49 and 59 end in a double-byte glyph. A scissor alone drops
    // this suffix entirely if the label still wraps onto a third line.
    rows[1].description.resize(rows[1].description.size()-2);
    Require(full!=draw(-1),"Last description glyph has no visible effect");
}

struct Home {
    RoomCalendarItems calendar;
    RoomSceneRows scene;
    RoomInventory inventory;
    RoomSceneModels models;

    void Load(const Path& assets) {
        std::string error;
        if (!calendar.Load(assets/"post-profile",error) || !inventory.Load(assets,error))
            throw std::runtime_error(error);
        Require(calendar.Update(date,date,0x800101)==4,"Unexpected November room decorations");
        scene.Load(assets/"post-profile");
    }

    void Bind(const Path& media) {
        std::string error;
        if (!models.Bind(media,calendar,scene,inventory,error)) throw std::runtime_error(error);
        Require(models.bound(),"Gift model manager failed to bind");
    }

    Bytes Save() const {
        return EncodeKscSaveGraph({0x90000002u,{},{inventory.SaveTable(),scene.SaveTable()}});
    }

    void Restore(const Bytes& bytes) {
        std::size_t used=0;
        const auto root=DecodeKscSaveGraph(bytes.data(),bytes.size(),used);
        Require(used==bytes.size() && root.children.size()==2,"Invalid gift save graph extent");
        inventory.RestoreSaveTable(root.children.at(0));
        scene.RestoreSaveTable(root.children.at(1));
        Require(Save()==bytes,"Gift or scene rows changed during the save round trip");
    }
};

struct Trial {
    unsigned seed;
    std::uint64_t next_state;
    unsigned x;
};

Trial Select(unsigned item,unsigned index,unsigned count,unsigned width,unsigned half_span) {
    // The room starts with no placed inventory. With one or two eligible
    // spots, the first draw is consumed and only the second breaks a tie.
    // The second draw is even at 65536 and odd at zero. Consecutive
    // initializer values can yield the same tie decision for many rows.
    const unsigned seed=count==1?item:(index==0?65536u:0u);
    RngNativeOwner reference;
    reference.ApplyInitializerTimeT32(seed,1,"Catalogue reference");
    reference.NextC3234();
    if (count==2) Require(reference.NextC3234()%2==index,"Wrong tie selection");
    const int left=1+int(reference.NextC3234()%20);
    const int right=1+int(reference.NextC3234()%20);
    const int slack=2*int(half_span)-int(width);
    const int x=-int(half_span)+int(width)/2+slack*left/(left+right);
    return {seed,reference.Snapshot().seed,integer|(unsigned(x)&0x0fffffffu)};
}

void CheckOwners(const Home& home,const Home& source,int slot,unsigned handle,unsigned spot,
                 unsigned selector,unsigned x) {
    std::set<unsigned> live;
    const auto claim=[&](unsigned word) {
        Require(word>=integer && word<integer+100 && live.insert(word).second,
                "Invalid or shared room model handle");
    };
    if (handle) claim(handle);
    Require(home.inventory.count()==170,"Gift inventory lost an item");
    for (int i=0;i<RoomInventory::slot_count;++i) {
        const auto* before=source.inventory.slot_item(i);
        const auto* after=home.inventory.slot_item(i);
        Require(before && after && before->id==after->id && after->slot==i &&
                before->name==after->name && before->description==after->description,
                "Placement changed a gift identity or string");
        auto expected=before->fields;
        if (i==slot) {
            expected[6]=handle;
            expected[7]=handle ? integer|spot : 0;
            expected[8]=selector ? integer|selector : 0;
            expected[9]=handle ? x : integer;
        }
        Require(after->fields==expected && after->category==(i==slot && handle ? 0 : 1),
                "Incorrect inventory position, category or neighbouring row");
    }
    const auto rows=[&](const auto& current,const auto& original,bool calendar) {
        for (std::size_t i=0;i<current.size();++i) {
            auto expected=original[i];
            if (calendar && handle && spot>=6 && spot<=8 && expected[5]==(integer|spot)) expected[7]=0;
            if (expected[7]) {
                claim(current[i][6]);
                expected[6]=current[i][6];
            }
            Require(current[i]==expected,"Gift displaced an unrelated model or lost a calendar item");
        }
    };
    rows(home.calendar.rows(),source.calendar.rows(),true);
    rows(home.scene.rows(),source.scene.rows(),false);
}

// For GAME33, force each side of the allocation order with unmodified,
// single-location gifts. Only the new gift may acquire a model handle.
template<class Render>
void CheckReflow(const Path& assets,const Path& media,const Home& source,
                 const Render& draw,const Bytes& empty) {
    struct Pair { unsigned spot,first,second; };
    constexpr Pair pairs[]{{10,100,126},{11,95,20},{13,26,133},
                           {14,152,69},{15,37,38},{17,121,46}};
    unsigned trials=0,moved=0,visible=0,reloaded=0;
    for (const auto& pair:pairs) for (const bool reverse:{false,true}) {
        const auto first=reverse?pair.second:pair.first, second=reverse?pair.first:pair.second;
        const int a=RoomInventory::slot_count-1-int(first), b=RoomInventory::slot_count-1-int(second);
        auto layout=[&](unsigned item) {
            const auto bytes=ReadAsset(media/("gift-"+std::to_string(item)+".layout"));
            Require(Number(bytes,0,2)==item && Number(bytes,4,2)==1,"Ambiguous gift location");
            return bytes;
        };
        const auto one=layout(first),two=layout(second);
        const int half=int(Number(one,8,2)),width=int(Number(one,2,2)),added=int(Number(two,2,2));
        const auto parent=Number(one,6,2);
        Require(parent==Number(two,6,2) && half==int(Number(two,8,2)) && width+added<=2*half,
                "This pair cannot share one parent");

        auto live=std::make_unique<Home>(source);
        live->Bind(media);
        std::string error;
        auto place=[&](int slot,unsigned seed) {
            RngNativeOwner rng;
            rng.ApplyInitializerTimeT32(seed,1,"Shared gift placement");
            if (!live->models.PlaceGift(media,live->calendar,live->inventory,slot,rng,error))
                throw std::runtime_error(error);
            return rng.Snapshot().seed;
        };
        const auto control=Select(first,0,1,width,half);
        Require(place(a,control.seed)==control.next_state,"Wrong first gift draw count");
        const auto prior=live->inventory.slot_item(a)->fields;
        Require(prior[6]>=integer && prior[7]==(integer|pair.spot) &&
                prior[8]==(integer|parent) && prior[9]==control.x,"First gift location");
        Bytes before,after,restored;
        draw(*live,before);

        // A two-item row has three random gaps and no shuffle passes.
        const auto seed=0x10000u+second;
        RngNativeOwner reference;
        reference.ApplyInitializerTimeT32(seed,1,"Shared gift gaps");
        reference.NextC3234();
        const int left=1+int(reference.NextC3234()%20);
        const int middle=1+int(reference.NextC3234()%20);
        const int right=1+int(reference.NextC3234()%20);
        const int slack=2*half-width-added, sum=left+middle+right;
        const int start=-half+slack*left/sum;
        const auto word=[](int x){return integer|(unsigned(x)&0x0fffffffu);};
        const auto x=word(start+width/2), y=word(start+width+slack*middle/sum+added/2);
        Require(place(b,seed)==reference.Snapshot().seed,"Wrong shared gift draw count");
        auto expected=prior;
        expected[9]=x;
        Require(live->inventory.slot_item(a)->fields==expected,"Existing gift lost its handle or moved incorrectly");
        const auto other=live->inventory.slot_item(b)->fields;
        Require(other[6]>=integer && other[6]!=prior[6] && other[7]==prior[7] &&
                other[8]==prior[8] && other[9]==y,"Added gift replaced its neighbour");

        auto again=std::make_unique<Home>();
        again->Load(assets);
        again->Restore(live->Save());
        again->Bind(media);
        Require(again->inventory.PlacementWord(a,9)==x && again->inventory.PlacementWord(b,9)==y,
                "Rebinding changed saved offsets");
        for (auto home:{live.get(),again.get()}) {
            if (!home->models.StoreGift(home->calendar,home->inventory,b,error)) throw std::runtime_error(error);
            Require(!home->inventory.PlacementWord(b,6) && home->inventory.PlacementWord(a,9)==x,
                    "Storing the second gift also moved its neighbour");
        }
        // Removing the new gift isolates the survivor. A write to field 9
        // without moving its live model leaves the old pixels on screen.
        draw(*live,after);
        draw(*again,restored);
        Require(restored==after && after!=empty,"Moved model differs after restoring the graph");
        ++reloaded;
        if (x!=prior[9]) ++moved;
        if (before!=after) ++visible;
        ++trials;
    }
    std::cout << "Gift reflow spots=6 pairs=" << trials << " existing=" << moved
              << " changed=" << visible << " restored=" << reloaded << '\n';
    Require(trials==12 && moved==12 && visible==12 && reloaded==12,"Incomplete shared gift reflow");
}
} // namespace gift_catalogue_checks

int CheckGiftCatalogue(const std::filesystem::path& game) {
    using namespace gift_catalogue_checks;
    const auto assets=game/"assets/game", media=assets/"post-profile";
    auto source=std::make_unique<Home>();
    source->Load(assets);
    FillCatalogue(source->inventory,media);
    CheckInventoryCaptions(assets,source->inventory,RoomFont(game));
    RngNativeOwner scene_rng;
    scene_rng.ApplyInitializerTimeT32(0,1,"Catalogue room decorations");
    const auto minute=dokodemo::recovered::CalendarScalar7C660(
        dokodemo::recovered::CalendarRecord689B8({2026,11,19,11,32}));
    source->scene.Update(int((minute/1440+5)%7),date,scene_rng);
    Require(std::any_of(source->scene.rows().begin(),source->scene.rows().end(),
            [](const auto& row){return row[7]==(integer|19);}),"Missing independent room decoration");

    RoomMesh room;
    std::string error;
    if (!room.Load(media/"bg_room.bin",error)) throw std::runtime_error(error);
    constexpr float y=3.7320508f, x=y*272/480, z=10500.f/10300.f;
    constexpr std::array<float,16> camera{x,0,0,0, 0,0,z,1, 0,y,0,0,
                                         0,-980*y,4400*z-2080000.f/10300.f,4400};
    const std::vector<std::pair<unsigned,std::uint32_t>> clips{{5,11*216000+32*3600},{21,0},{19,0}};
    const auto lighting=room.Lighting(clips);
    const Bytes empty(2*1024*1024);
    Bytes initial,frame;
    const auto draw=[&](const Home& home,Bytes& pixels) {
        pixels=empty;
        Require(home.models.DrawGifts(room,clips,camera,pixels,0,&lighting),"Gift draw failed");
    };

    CheckReflow(assets,media,*source,draw,empty);

    // Exercise the same home model teardown and return as an outing. Keep
    // both alternative placements visible while a gift replaces the wallpaper.
    {
        const auto room_rgb=[&](const Home& home) {
            constexpr std::array<float,16> world{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
            Bytes rgb;
            rgb.reserve(2*480*272*3);
            for (const int pan:{-950,600}) {
                auto view=camera;
                view[12]=-float(pan)*x;
                auto rig=lighting;
                RoomDrawQueue layers;
                rig.queue=&layers;
                Bytes page=empty;
                Require(home.models.Draw(room,clips,view,page,0,&rig) &&
                        room.Draw(clips,world,view,page,0,&rig) &&
                        home.models.DrawGifts(room,clips,view,page,0,&rig) &&
                        layers.Draw(page,0,nullptr),"Could not composite the furnished room");
                for(unsigned row=0;row<272;++row) for(unsigned col=0;col<480;++col) {
                    const auto* p=page.data()+4*(row*512+col);
                    rgb.insert(rgb.end(),p,p+3);
                }
            }
            return rgb;
        };
        auto live=std::make_unique<Home>(*source);
        live->Bind(media);
        const auto slot=[](int id){return RoomInventory::slot_count-1-id;};
        const auto place=[&](int id,unsigned spot,unsigned parent) {
            RngNativeOwner rng;
            rng.ApplyInitializerTimeT32(65536,1,"Occupied alternative gift placement");
            if (!live->models.PlaceGift(media,live->calendar,live->inventory,slot(id),rng,error))
                throw std::runtime_error(error);
            const auto& row=live->inventory.slot_item(slot(id))->fields;
            Require(row[6] && row[7]==(integer|spot) && row[8]==(parent?(integer|parent):0u),
                    "Gift chose the wrong occupied spot or parent");
        };
        const auto store=[&](Home& home,int id) {
            if (!home.models.StoreGift(home.calendar,home.inventory,slot(id),error))
                throw std::runtime_error(error);
        };
        const auto stock=room_rgb(*live);
        place(117,6,0);
        const auto wallpaper=room_rgb(*live);
        // Both layouts offer spots 9 and 11. The seed favours the first
        // in a tie, so only the occupied width sends 47 to the other parent.
        place(98,9,6);
        const auto first=room_rgb(*live);
        place(47,11,8);
        const auto both=room_rgb(*live);
        Require(stock!=wallpaper && wallpaper!=first && first!=both,
                "A wall or shelf placement contributed no visible RGB");
        auto cold=std::make_unique<Home>();
        cold->Load(assets);
        cold->Restore(live->Save());
        cold->Bind(media);
        live->models.Clear();
        live->Bind(media);
        Require(room_rgb(*live)==both && room_rgb(*cold)==both,
                "Returning home or reloading changed an occupied placement");
        // Remove opposite items. A renderer which dropped 98 while adding
        // 47 would still pass a comparison with the first gift alone.
        store(*cold,98);
        const auto other=room_rgb(*cold);
        Require(other!=both && other!=wallpaper && other!=first &&
                cold->inventory.PlacementWord(slot(47),7)==(integer|11),
                "A gift vanished or switched parents during rebind");
        store(*live,47);
        Require(room_rgb(*live)==first,"Storing the alternate gift disturbed the first");
        store(*live,98);
        Require(room_rgb(*live)==wallpaper,"Storing both gifts lost the replacement wallpaper");
        store(*live,117);
        Require(room_rgb(*live)==stock,"Default wallpaper did not return after the outing");
    }

    // The mask table includes 38 non-inventory definitions. Pin both the
    // layout data and the RSM1 sequence in numeric ID order to catch swaps.
    const auto masks=ReadAsset(media/"gift-placement-masks.bin");
    Require(masks.size()==208*4 && std::all_of(masks.begin()+170*4,masks.end(),
            [](std::uint8_t b){return b==0;}),"Invalid gift placement mask extent");
    dokodemo::core::Sha256 layouts,models;
    layouts.update(masks.data(),masks.size());
    unsigned items=0,placements=0,motions=0,restored=0,stored=0,hidden=0,visible=0;
    for (unsigned id=0;id<170;++id) {
        const auto prefix="gift-"+std::to_string(id);
        const auto raw=ReadAsset(media/(prefix+".layout"));
        const auto mesh=ReadAsset(media/(prefix+".bin"));
        layouts.update(raw.data(),raw.size());
        models.update(mesh.data(),mesh.size());
        Require(Number(mesh,0,4)==0x314d5352 && Number(mesh,4,4)<=3,"Invalid gift model header");
        const auto motion_count=Number(mesh,4,4);
        motions+=motion_count;
        const auto width=Number(raw,2,2), count=Number(raw,4,2);
        Require(Number(raw,0,2)==id && width && (count==1 || count==2) && raw.size()==6+4*count,
                "Invalid gift placement record");
        const auto mask=Number(masks,4*id,4);
        unsigned index=0;
        for (unsigned spot=0;spot<20;++spot) {
            if (!(mask&(1u<<spot))) continue;
            try {
                // Derive expectations directly from the packed bytes. PlaceGift
                // independently runs the game's ReadGiftPlacementLayout path.
                Require(index<count,"More room spots than authored positions");
                const auto selector=Number(raw,6+4*index,2), half=Number(raw,8+4*index,2);
                Require(selector<=9 && width<=2*half,"Invalid room gift attachment or interval");
                const auto trial=Select(id,index,count,width,half);
                const int slot=RoomInventory::slot_count-1-int(id);
                auto live=std::make_unique<Home>(*source);
                live->Bind(media);
                unsigned next=integer;
                for (const auto& row:live->calendar.rows()) if (row[7]) ++next;
                for (const auto& row:live->scene.rows()) if (row[7]) ++next;
                for (const auto& row:live->calendar.rows()) {
                    if (row[7]==(integer|spot) && spot>=6 && spot<=8) {
                        next=row[6]; // HideCalendar frees this slot before registration.
                        ++hidden;
                        break;
                    }
                }
                const auto place=[&](Home& home,unsigned handle) {
                    RngNativeOwner rng;
                    rng.ApplyInitializerTimeT32(trial.seed,1,"Catalogue empty spot");
                    if (!home.models.PlaceGift(media,home.calendar,home.inventory,slot,rng,error))
                        throw std::runtime_error(error);
                    Require(rng.Snapshot().seed==trial.next_state,"Wrong placement RNG draw count");
                    CheckOwners(home,*source,slot,handle,spot,selector,trial.x);
                };
                place(*live,next);
                draw(*live,initial);
                if (initial!=empty) ++visible;
                if (motion_count) {
                    live->models.AdvanceGifts();
                    draw(*live,frame);
                }
                ++placements;

                auto again=std::make_unique<Home>();
                again->Load(assets);
                again->Restore(live->Save());
                again->Bind(media);
                // 39BD binds inventory before the calendar and scene models.
                // Integer zero is the first model handle. NIL means no model.
                CheckOwners(*again,*source,slot,integer,spot,selector,trial.x);
                draw(*again,frame);
                Require(frame==initial,"Rebinding changed the gift's initial draw");
                ++restored;
                if (!again->models.StoreGift(again->calendar,again->inventory,slot,error))
                    throw std::runtime_error(error);
                // 3405 clears the spot and displacement but keeps the selector.
                CheckOwners(*again,*source,slot,0,spot,selector,trial.x);
                draw(*again,frame);
                Require(frame==empty,"A stored gift was still drawn");
                place(*again,integer); // Registration must reclaim the released slot.
                ++stored;
                ++index;
            } catch (const std::exception& ex) {
                throw std::runtime_error(prefix+" spot "+std::to_string(spot)+" failed. "+ex.what());
            }
        }
        Require(index==count && mask<(1u<<20),"Gift mask disagrees with the stored positions");
        ++items;
    }
    Require(dokodemo::core::hex_digest(layouts.digest())==
            "6d9ac46a4bbaa515645775582e73be587bdb9fff405eb0408441053e4febc912",
            "Gift masks or placement records changed");
    Require(dokodemo::core::hex_digest(models.digest())==
            "ee406156676839762f8c2095e563fbbacdd581ba8387d805e4845f47b3287d9d",
            "Gift models or BOOT motion order changed");
    Require(items==170 && placements==201 && motions==32 && restored==201 && stored==201 &&
            hidden==19 && visible==201,"Incomplete room gift placement coverage");
    std::cout << "Gift catalogue items=" << items << " placements=" << placements << " clips=" << motions
              << " restored=" << restored << " stored=" << stored << " calendar=" << hidden << " visible=" << visible << '\n';
    return 0;
}
