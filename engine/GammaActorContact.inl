// Called from CPHActorCharacter::PhTune after normal ground contacts and
// before island integration. The offline person is a kinematic obstacle.
if(b_single_game&&m_body&&strstr(Core.Params,"-gamma_yanov")){
    auto* owner=inl_ph_world().ObjectSpace().GetStaticModel();
    GammaContact::Frame frame;
    if(GammaContact::snapshot(owner,frame)){
        const float* center=dBodyGetPosition(m_body);
        const float bottom=center[1]-m_radius;
        const float top=bottom+m_cyl_hight+2.f*m_radius;
        const float clearance=m_radius+GammaContact::radius;
        auto* island=CPHObject::Island().DActiveIsland();
        for(unsigned i=0;i<frame.count&&island->MaxJoints()>0;++i){
            const auto& person=frame.people[i];
            const auto& feet=person.feet;
            if(bottom>=feet.y+GammaContact::height||top<=feet.y)continue;
            const float dx=center[0]-feet.x,dz=center[2]-feet.z;
            const float d2=dx*dx+dz*dz;
            if(d2>=clearance*clearance)continue;
            const float distance=_sqrt(d2);
            const float nx=distance>.0001f?dx/distance:1.f;
            const float nz=distance>.0001f?dz/distance:0.f;
            dContact hit{};
            hit.surface.mode=dContactSoftERP|dContactSoftCFM;
            hit.surface.mu=0.f;
            hit.surface.soft_erp=.35f;
            hit.surface.soft_cfm=.00002f;
            hit.geom.depth=std::min(.08f,clearance-distance);
            hit.geom.normal[0]=nx;hit.geom.normal[2]=nz;
            hit.geom.pos[0]=center[0]-nx*m_radius;
            hit.geom.pos[1]=center[1];
            hit.geom.pos[2]=center[2]-nz*m_radius;
            auto joint=dJointCreateContact(0,ContactGroup,&hit);
            island->ConnectJoint(joint);
            dJointAttach(joint,m_body,0);
            GammaContact::record(owner,person.id,clearance-distance);
        }
    }
}
