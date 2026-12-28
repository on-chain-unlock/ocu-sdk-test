#define N TEE_PARAM_TYPE_NONE
#define IN TEE_PARAM_TYPE_MEMREF_INPUT
#define OUT TEE_PARAM_TYPE_MEMREF_OUTPUT
#define VI TEE_PARAM_TYPE_VALUE_INPUT
#define VO TEE_PARAM_TYPE_VALUE_OUTPUT
#define T(a,b,c) TEE_PARAM_TYPES(a,b,c,N)
#define DENY TEE_ERROR_ACCESS_DENIED

struct credential {unsigned char key[32],verifier[32];
#ifdef _WIN32
    TpmSlot slot;
#endif
};
struct record {
    uint32_t version,token,collection;
    char rpc[128];
    /* marker SHA256, policy SHA256, revision LE64, block LE32,
       attempts LE32, wall timestamp LE64. No pointers or native size_t. */
    unsigned char anchor[152],pin[65];
    struct credential active;
#ifdef _WIN32
    TpmSlot staged,retiring;
#endif
    uint32_t bound;
    TEE_UUID client;
    // Retain the record layout. The first eight reserved bytes hold
    // the TPM generation, authenticated together with anchor and PIN ID.
    unsigned char identity[64],index[65];
    uint32_t relay,matrix,count,events,last,alert,invalid;
};
static struct record saved;
static TEE_UUID caller;

static uint32_t opened,ready,ticket,matched,loaded,started;
static uint32_t le32(const unsigned char *p) {
    return p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
static uint64_t le64(const unsigned char *p) {
    return le32(p)|((uint64_t)le32(p+4)<<32);
}
static uint32_t failures(void){return saved.count;}
static uint32_t now(void);
static TEE_Result store(struct record*);
static uint32_t cold;
static void wipe(void* p,size_t n){volatile unsigned char* b=(volatile unsigned char*)p;while(n--)*b++=0;}
#ifdef _WIN32
static unsigned transitionStage;
#endif
static struct credential pending;
static unsigned char pendingId[65];
static void discard(void){
#ifdef _WIN32
    if(pending.slot.idx && pending.slot.idx==saved.staged.idx && pending.slot.idx!=saved.active.slot.idx){
        tpm.retire(pending.slot,true);
        if(saved.staged.idx==pending.slot.idx){
            struct record clean=saved;
            wipe(&clean.staged,sizeof(clean.staged));
            if(store(&clean)!=TEE_SUCCESS){wipe(&clean,sizeof(clean));throw std::runtime_error("discard");}
            wipe(&clean,sizeof(clean));
        }
    }
#endif
wipe(&pending,sizeof(pending));wipe(pendingId,65);}
static int activate(struct record* r){
    if(!r->pin[0]){
#ifdef _WIN32
        if(r->staged.idx)return 0;
        r->retiring=saved.active.slot;
#endif
        wipe(&r->active,sizeof(r->active));r->count=0;return 1;
    }
    if(saved.bound&&!TEE_MemCompare(saved.pin,r->pin,65))return 1;
    if(TEE_MemCompare(pendingId,r->pin,65))return 0;
#ifdef _WIN32
    if(pending.slot.idx){
        r->retiring=saved.active.slot;
        wipe(&r->staged,sizeof(r->staged));
    }
#endif
    r->active=pending;r->invalid=r->count=0;
    return 1;
}
static uint32_t remaining(void) {
    uint32_t n=failures(),t=now();
    uint32_t elapsed=t>=started?t-started:0;
    uint32_t hold=cold&&elapsed<300?300-elapsed:0;
    if(n<3)return hold;
    uint32_t limit=n>=9?14400u:300u<<(n-3);
    return elapsed>=limit?0:limit-elapsed;
}
static int copy(const TEE_Param *p,void *dst,size_t n){
    if(!p->memref.buffer||p->memref.size!=n)return 0;
    TEE_MemMove(dst,p->memref.buffer,n);return 1;
}
static int ishex(const unsigned char *p,size_t n){
    for(size_t i=0;i<n;++i)if(!((p[i]>='a'&&p[i]<='f')||
        (p[i]>='A'&&p[i]<='F')||(p[i]>='0'&&p[i]<='9')))return 0;
    return 1;
}
static TEE_Result advance(TEE_Param p[4],struct record *r) {
    /* mode 0 checks an existing marker, 1 advances it, 2 enrolls a
       validated legacy policy, 3 checks an empty installation. */
    uint32_t mode=p[0].value.a;
    unsigned char buf[280];
    if(!copy(&p[1],buf,sizeof(buf))||!copy(&p[2],r->pin,65))return DENY;
    if(!ishex(buf+216,64))return DENY;
    if(saved.identity[0]&&TEE_MemCompare(saved.identity,buf+216,64))return DENY;
    TEE_MemMove(r->identity,buf+216,64);
    if(mode==3){
        if(saved.bound)return DENY;
        return saved.identity[0]?TEE_SUCCESS:store(r);
    }
    if((mode>2&&mode!=4)||r->pin[64]||(r->pin[0]&&!ishex(r->pin,64)))return DENY;
    TEE_MemMove(r->anchor,buf+64,152);
    unsigned char *a=r->anchor,*old=saved.anchor;
    uint64_t rev=le64(a+128),prev=le64(old+128);
    uint32_t count=le32(a+140);
    if(!ishex(a,128)||!le32(a+136)||count>0x7fffffff||
       (!!count!=!!le64(a+144)))return DENY;
    if(!saved.bound){
        if(!mode||mode==4||(mode==1&&count))return DENY;
        if(!activate(r))return DENY;
        r->bound=1;started=now();TEE_Result rc=store(r);if(rc==TEE_SUCCESS)discard();return rc;
    }
    if(mode==4)return !TEE_MemCompare(old,a,152)?TEE_SUCCESS:DENY;
    if(mode!=1)return !TEE_MemCompare(old,a,152)&&!TEE_MemCompare(saved.pin,r->pin,65)?TEE_SUCCESS:DENY;
    if(rev>prev&&!activate(r))return DENY;
    int fresh=rev>prev && r->pin[0] && TEE_MemCompare(saved.pin,r->pin,65);
    if((!fresh&&TEE_MemCompare(buf,old,64))||rev<prev||le32(a+136)<le32(old+136))return DENY;
    if(rev==prev){
        TEE_MemMove(r->pin,saved.pin,65);
        if(TEE_MemCompare(old+64,a+64,76))return DENY;
    }
    TEE_Result rc=store(r);
    if(rc==TEE_SUCCESS&&rev>prev)discard();
    return rc;
}
static TEE_Result command(uint32_t cmd,uint32_t typ,TEE_Param p[4],struct record *r){
    if(cmd==TZ_CMD_VERSION&&typ==T(VO,N,N)){p[0].value.a=6;p[0].value.b=storageKind;return TEE_SUCCESS;}
    if(cmd==0x1016&&typ==T(VO,N,N)){p[0].value.a=loaded;return TEE_SUCCESS;}
    if((cmd==TZ_CMD_STORE_SECRETS||cmd==0x1017)&&typ==T(VI,IN,IN)&&!ready){
        if(cmd==0x1017&&loaded)return DENY;
        size_t n=p[1].memref.size;
        if(!n||n>128||!p[0].value.a||!p[0].value.b)return DENY;
        r->client=caller;r->version=5;r->token=p[0].value.a;r->collection=p[0].value.b;
        TEE_MemFill(r->rpc,0,128);
        if(!copy(&p[1],r->rpc,n)||r->rpc[n-1])return DENY;
        if(loaded&&(saved.token!=r->token||saved.collection!=r->collection))return DENY;
        // Initialize an unused backend in volatile memory only.
        if(cmd==0x1017){saved=*r;ready=1;return TEE_SUCCESS;}
        TEE_Result rc=loaded&&!TEE_MemCompare(saved.rpc,r->rpc,128)?TEE_SUCCESS:store(r);
        ready=rc==TEE_SUCCESS;return rc;
    }
    if(!ready)return DENY;
    if(cmd==0x1014&&typ==0){discard();return erase_record();}
    if(cmd==0x1013&&typ==0){r->invalid=r->alert=1;return store(r);}
    if(cmd==0x1012&&typ==0&&!saved.invalid&&saved.bound&&saved.pin[0]){
#ifdef _WIN32
        if(saved.active.slot.idx&&saved.count)tpm.reset(saved.active.slot,3);
#endif
        r->count=0;cold=0;return store(r);
    }
    if(cmd==0x1011&&typ==T(VO,VO,N)){
        p[0].value.a=saved.count;p[0].value.b=saved.events;
        p[1].value.a=saved.last;p[1].value.b=saved.alert|(saved.invalid<<1);
        return TEE_SUCCESS;
    }
    if(cmd==TZ_CMD_DISCARD&&typ==0){discard();return TEE_SUCCESS;}
    if(cmd==0x1015&&typ==T(VO,N,N)){
        p[0].value.a=saved.bound&&storageKind==1;
#ifdef _WIN32
        if(storageKind==3&&saved.bound&&le64(saved.index)){
            tpm.checkEpoch(le64(saved.index));
            p[0].value.a=1;
        }
#endif
        return TEE_SUCCESS;
    }
    if(cmd==TZ_CMD_ANCHOR&&typ==T(VI,IN,IN))return advance(p,r);
    if((cmd==TZ_CMD_STAGE&&typ==T(IN,OUT,N))||(cmd==TZ_CMD_VERIFY_PIN&&typ==T(IN,VI,N))){
        size_t len=p->memref.size;
        unsigned char raw[128]={0},digest[32]={0};
        uint32_t priorAlert=saved.alert,priorLast=saved.last;
        int stage=cmd==TZ_CMD_STAGE;
#ifdef __cplusplus
        struct BufferGuard {unsigned char* p;~BufferGuard(){wipe(p,128);}} guard{raw};
#endif
        if(len<4||len>sizeof(raw)||!p->memref.buffer)return DENY;
        if(!stage){
            if(saved.invalid||remaining()||!saved.bound||!saved.pin[0])return DENY;
            if(r->count<0x7fffffffu)r->count++;
            if(r->count>=3){r->events++;r->last=p[1].value.a;r->alert=1;}
            if(store(r)!=TEE_SUCCESS)return DENY;
            started=now();cold=0;
            ticket=matched=0;
        }
        if(len<4||len>sizeof(raw)||!copy(p,raw,len))return DENY;
        if(stage){
            discard();
            if(!p[1].memref.buffer||p[1].memref.size!=65||
               !random32(pending.key)||!random32(digest)||
               !mac32(pending.key,raw,len,pending.verifier)){
                discard();wipe(raw,sizeof(raw));wipe(digest,32);return DENY;
            }
#ifdef _WIN32
            if(transitionStage==3){
                tpm.prepare(pending.slot,saved.active.slot);
                tpm.pendingAuth(pending.slot,raw,len,pending.verifier,digest);
                for(unsigned i=0;i<32;i++)pending.verifier[i]^=pending.key[i];
            }else if(storageKind==3&&transitionStage!=4){
                struct TpmSlot prepared={};
                tpm.prepare(prepared,saved.active.slot);
                wipe(&pending,64);
                *r=saved;r->staged=prepared;
                wipe(&prepared,sizeof(prepared));
                if(store(r)!=TEE_SUCCESS){discard();wipe(raw,sizeof(raw));return DENY;}
                tpm.definePrepared(saved.staged,saved.active.slot,raw,len,digest);
                pending.slot=saved.staged;
            }
#endif
            const char digits[]="0123456789abcdef";
            for(unsigned i=0;i<32;i++){
                pendingId[2*i]=digits[digest[i]>>4];pendingId[2*i+1]=digits[digest[i]&15];
            }
            TEE_MemMove(p[1].memref.buffer,pendingId,65);
        }else{
            int ok=mac32(saved.active.key,raw,len,digest);
            volatile unsigned diff=0;
            for(unsigned i=0;i<32;i++)diff|=digest[i]^saved.active.verifier[i];
            matched=ok&&!diff;
#ifdef _WIN32
            if(storageKind==3)matched=tpm.verify(saved.active.slot,raw,len,saved.count);
#endif
            if(matched){
                r->count=0;
                if(saved.count>=3){r->events--;r->alert=priorAlert;r->last=priorLast;}
                if(store(r)!=TEE_SUCCESS)matched=0;
            }
        }
        wipe(raw,sizeof(raw));wipe(digest,32);
        return stage||matched?TEE_SUCCESS:DENY;
    }
    if(typ==T(VO,N,N)){
        if(cmd==TZ_CMD_REMAINING)p[0].value.a=remaining();
        else if(cmd==TZ_CMD_READ_COLLECTION)p[0].value.a=saved.collection;
        else if(cmd==TZ_CMD_READ_TOKEN)p[0].value.a=saved.token;
        else return DENY;
        return TEE_SUCCESS;
    }
    if(cmd==TZ_CMD_READ_RPC&&typ==T(OUT,N,N)&&p->memref.buffer&&p->memref.size>=128){
        TEE_MemMove(p->memref.buffer,saved.rpc,128);p->memref.size=128;return TEE_SUCCESS;
    }
    return TEE_ERROR_NOT_SUPPORTED;
}
