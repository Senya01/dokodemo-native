// Include before room_meeting_test.inc. Only the isolated, unlinked Toro
// fixture starts one point below promotion. The linked route keeps its save.
namespace shiritori_cold_checks {
using namespace dokodemo::gameplay;
constexpr std::uint32_t number=0x20000000u;

void Seed(RoomSaveOwners& owners) {
    RoomExchangeSave score;
    score.Restore(owners.rank_item,owners.exchange_points);
    Require(score.points()==0 && score.item_row()==RoomExchangeSave::Row{},
            "Expected an unranked Shiritori donor");
    owners.exchange_points.children.at(0).word=number+19;
}

void Check(const RoomSaveOwners& before,const RoomSaveOwners& after,unsigned side,bool completed,
           std::size_t accepted,const RetailSaveProfile::Calendar& calendar) {
    RoomExchangeSave restored;
    restored.Restore(after.rank_item,after.exchange_points);
    const unsigned start=before.exchange_points.children.at(0).word-number;
    Require((start==0 || start==19) && (!completed || (side && accepted>=5 && accepted<=6)),
            "Unexpected starting score or paired word count");
    const auto award=completed ? unsigned(accepted)+(side==2 ? 2u : 0u) : 0u;
    const auto total=start+award;
    const bool promoted=total>=20;
    Require(after.exchange_points.children.at(0).word==number+total && restored.points()==int(total) &&
            restored.rank()==(promoted ? 0 : -1),"Wrong cold Shiritori award or placement bonus");
    const auto& row=restored.item_row();
    if (promoted) {
        const auto bcd=[](unsigned n){ return 16*(n/10)+n%10; };
        const auto date=bcd(calendar[6]-2000)*65536+bcd(calendar[5])*256+bcd(calendar[4]);
        const RoomExchangeSave::Row expected{number+202,0,0,number,number+date,number,row[6],number+5,0,number};
        Require(row==expected && row[6]>=number && row[6]<number+100,
                "The first Shiritori trophy was absent or unbound in the cold save");
    } else Require(row==RoomExchangeSave::Row{},"Premature trophy on an unranked Shiritori save");
    std::cout<<"Shiritori cold side "<<side<<" accepted "<<accepted<<" award "<<award
             <<" points "<<start<<"->"<<total<<" rank "<<restored.rank()
             <<" model "<<(row[0] ? int(row[0]-number) : -1)<<'\n';
}
} // namespace shiritori_cold_checks
