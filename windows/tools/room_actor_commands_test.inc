// Distinguish an actor that finished from one that released the caller but
// kept playing. Do not equate admission of an ASC with either outcome.
char ExerciseCommand(ColdRoomActor& actor, unsigned original, unsigned& steps, ActorCueTest& cues) {
    Check(actor.command()==original && !actor.command_ready(),"Command was not admitted cleanly");
    bool transferred=false;
    auto advance=[&] {
        Check(++steps<=20000,"Command did not release its caller");
        cues.Step(actor);
        for (auto v:actor.position()) Check(std::isfinite(v),"Invalid actor position");
        if (actor.command() && actor.command()!=original) transferred=true;
    };
    do advance(); while (!actor.command_ready());
    // A normal 8031 yields one frame before 8000 or 8043. A repeating
    // motion may release at 8021 or enter a new loop after that yield.
    if (actor.command()) advance();
    if (!actor.command()) {
        Check(actor.command_ready(),"Finite command did not leave the actor released");
        return transferred ? 'T' : 'D';
    }
    for (unsigned i=0;i<120;++i) {
        advance();
        Check(actor.command()==original && actor.command_ready(),"Unexpected state after a repeat release");
    }
    Check(!transferred && actor.Request(39) && !actor.command_ready(),"Failed to hand off a running loop");
    do advance(); while (!actor.command_ready());
    Check(actor.command()==39,"Follow-up command failed after a repeat");
    return 'R';
}

void VerifyAllCommands(const std::filesystem::path& dir) {
    for (unsigned model=0;model<6;++model) {
        ColdRoomActor initial;
        std::string error;
        if (!initial.Load(dir,model,1,error)) throw std::runtime_error(error);
        ActorCueTest cues(dir,model);
        auto actor=initial;
        std::string states;
        unsigned total=0,longest=0;
        for (unsigned cmd=1;cmd<=1294;++cmd) {
            if (!actor.Request(cmd)) {
                states+='.';
                continue;
            }
            unsigned steps=0;
            try {
                states+=ExerciseCommand(actor,cmd,steps,cues);
            } catch (const std::exception& e) {
                throw std::runtime_error("Actor "+std::to_string(model)+" ASC "+std::to_string(cmd)+
                                         " update "+std::to_string(steps)+" "+e.what());
            }
            total+=steps;
            longest=std::max(longest,steps);
            actor=initial;
        }
        Check(!actor.Request(1295),"Request outside the actor command table succeeded");
        cues.Report();
        std::cout<<"Command run "<<model<<" steps="<<total<<" longest="<<longest<<" states="<<states<<'\n';
    }
}
