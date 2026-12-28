#include <tee_internal_api.h>
#include <tee_internal_api_extensions.h>
#ifndef TEE_STORAGE_PRIVATE_RPMB
#include <tee_api_defines_extensions.h>
#endif
#include "ocu_ta.h"


static int random32(unsigned char* out){TEE_GenerateRandom(out,32);return 1;}
static int mac32(unsigned char* key,unsigned char* data,size_t n,unsigned char* out){
    TEE_ObjectHandle obj=TEE_HANDLE_NULL;
    TEE_OperationHandle op=TEE_HANDLE_NULL;
    TEE_Attribute attr;
    size_t size=32;
    if(TEE_AllocateTransientObject(TEE_TYPE_HMAC_SHA256,256,&obj)!=TEE_SUCCESS)return 0;
    TEE_InitRefAttribute(&attr,TEE_ATTR_SECRET_VALUE,key,32);
    int ok=TEE_PopulateTransientObject(obj,&attr,1)==TEE_SUCCESS&&
        TEE_AllocateOperation(&op,TEE_ALG_HMAC_SHA256,TEE_MODE_MAC,256)==TEE_SUCCESS&&
        TEE_SetOperationKey(op,obj)==TEE_SUCCESS;
    if(ok){
        TEE_MACInit(op,NULL,0);
        ok=TEE_MACComputeFinal(op,data,n,out,&size)==TEE_SUCCESS&&size==32;
    }
    if(op!=TEE_HANDLE_NULL)TEE_FreeOperation(op);
    TEE_FreeTransientObject(obj);return ok;
}
static uint32_t storageKind;
static TEE_Result erase_record(void);
#include "../SecureModule/Engine.h"
// All recovery state is per session and volatile. The protected v5 record
// already contains the device identity. No second persistent object is needed.
static unsigned char challenge[80];
static unsigned phase,authorized,anchored;
static void cancel_recovery(void){
    phase=authorized=0;wipe(challenge,sizeof(challenge));
}
static int equal_mac(const unsigned char *a,const unsigned char *b,size_t n){
    volatile unsigned diff=0;
    while(n--)diff|=*a++^*b++;
    return diff==0;
}
static unsigned nibble(unsigned char v){return v<='9'?v-'0':(v|32)-'a'+10;}
static const char name[]="ocu.pin.v5";
static const char probe_name[]="ocu.storage.probe.v1";
static uint32_t STORE_ID;
static int unavailable(TEE_Result rc){
    return rc==TEE_ERROR_ITEM_NOT_FOUND||rc==TEE_ERROR_NOT_SUPPORTED||
           rc==TEE_ERROR_STORAGE_NOT_AVAILABLE;
}
/* ITEM_NOT_FOUND also means the backend itself may be compiled out.
 * Probe only an empty installation, with a separate reserved object ID.
 * Reusing this ID also recovers a probe interrupted by loss of power.
 * The size matches the actual record. No identity or PIN data is written.
 * Once the create succeeds, any later error is fatal, not a fallback. */
static TEE_Result probe_storage(uint32_t id,int *can_fallback){
    TEE_ObjectHandle h=TEE_HANDLE_NULL;
    unsigned char sample[sizeof(struct record)],readback[sizeof(struct record)];
    size_t n=0;
    *can_fallback=0;
    TEE_GenerateRandom(sample,sizeof(sample));
    TEE_Result rc=TEE_CreatePersistentObject(id,probe_name,sizeof(probe_name)-1,
        TEE_DATA_FLAG_ACCESS_READ|TEE_DATA_FLAG_ACCESS_WRITE|
        TEE_DATA_FLAG_ACCESS_WRITE_META|TEE_DATA_FLAG_OVERWRITE,
        TEE_HANDLE_NULL,sample,sizeof(sample),&h);
    if(rc!=TEE_SUCCESS){*can_fallback=unavailable(rc);return rc;}
    TEE_CloseObject(h);
    h=TEE_HANDLE_NULL;
    rc=TEE_OpenPersistentObject(id,probe_name,sizeof(probe_name)-1,
        TEE_DATA_FLAG_ACCESS_READ|TEE_DATA_FLAG_ACCESS_WRITE_META,&h);
    if(rc!=TEE_SUCCESS)return TEE_ERROR_BAD_STATE;
    rc=TEE_ReadObjectData(h,readback,sizeof(readback),&n);
    if(rc!=TEE_SUCCESS)return TEE_ERROR_BAD_STATE;
    int match=n==sizeof(sample)&&!TEE_MemCompare(sample,readback,sizeof(sample));
    rc=TEE_CloseAndDeletePersistentObject1(h);
    if(rc!=TEE_SUCCESS||!match)return TEE_ERROR_BAD_STATE;
    return TEE_SUCCESS;
}
static TEE_Result erase_record(void){
    TEE_ObjectHandle h=TEE_HANDLE_NULL;
    TEE_Result rc=TEE_OpenPersistentObject(STORE_ID,name,sizeof(name)-1,TEE_DATA_FLAG_ACCESS_WRITE_META,&h);
    if(rc!=TEE_SUCCESS)return rc;
    rc=TEE_CloseAndDeletePersistentObject1(h);
    if(rc==TEE_SUCCESS){wipe(&saved,sizeof(saved));loaded=ready=0;}
    return rc;
}
static TEE_Result recovery(uint32_t cmd,uint32_t typ,TEE_Param p[4]){
    if(ready||!loaded||!saved.bound||!ishex(saved.identity,64)||
       TEE_MemCompare(&caller,&saved.client,sizeof(caller))){
        cancel_recovery();return DENY;
    }
    if(cmd==OCU_RECOVERY_ERASE){
        unsigned ok=authorized;cancel_recovery();
        if(!ok||typ!=T(N,N,N))return DENY;
        discard();anchored=0;
        return erase_record();
    }
    unsigned char key[32],proof[32]={0},expected[32]={0};
    for(size_t i=0;i<32;i++)
        key[i]=(unsigned char)((nibble(saved.identity[2*i])<<4)|nibble(saved.identity[2*i+1]));
    TEE_Result rc=DENY;
    if(cmd==OCU_RECOVERY_CHALLENGE){
        cancel_recovery();
        if(typ==T(VI,VI,OUT)&&p[0].value.a==saved.token&&p[0].value.b==saved.collection&&
           (p[1].value.a==1||p[1].value.a==2)&&p[1].value.b==storageKind&&
           p[2].memref.buffer&&p[2].memref.size==sizeof(challenge)){
            TEE_MemMove(challenge,"OCU-recover-v1",14);
            challenge[14]=(unsigned char)p[1].value.a;challenge[15]=(unsigned char)storageKind;
            TEE_GenerateRandom(challenge+16,32);
            if(mac32(key,(unsigned char*)&saved,sizeof(saved),challenge+48)){
                phase=p[1].value.a;
                TEE_MemMove(p[2].memref.buffer,challenge,sizeof(challenge));
                rc=TEE_SUCCESS;
            }
        }
    }else{
        unsigned requested=phase;
        if(cmd==OCU_RECOVERY_PROVE&&requested&&typ==T(IN,N,N)&&
           copy(&p[0],proof,32)&&mac32(key,challenge,sizeof(challenge),expected)&&
           equal_mac(proof,expected,sizeof(expected)))rc=TEE_SUCCESS;
        cancel_recovery();
        authorized=rc==TEE_SUCCESS&&requested==2;
    }
    wipe(key,sizeof(key));wipe(proof,sizeof(proof));wipe(expected,sizeof(expected));
    return rc;
}
static uint32_t now(void){TEE_Time t;TEE_GetSystemTime(&t);return t.seconds;}
static TEE_Result store(struct record *r) {
    TEE_ObjectHandle h=TEE_HANDLE_NULL;
    TEE_Result rc=TEE_CreatePersistentObject(STORE_ID,name,sizeof(name)-1,
        TEE_DATA_FLAG_ACCESS_READ|TEE_DATA_FLAG_ACCESS_WRITE|TEE_DATA_FLAG_OVERWRITE,
        TEE_HANDLE_NULL,r,sizeof(*r),&h);
    if(rc==TEE_SUCCESS){TEE_CloseObject(h);saved=*r;loaded=1;}
    else {ready=0;ticket=matched=0;}
    return rc;
}
TEE_Result TA_CreateEntryPoint(void) {
    uint32_t protection=0;
    if(TEE_GetPropertyAsU32(TEE_PROPSET_TEE_IMPLEMENTATION,
        "gpd.tee.systemTime.protectionLevel",&protection)!=TEE_SUCCESS||protection<1000)
        return TEE_ERROR_NOT_SUPPORTED;
    TEE_ObjectHandle h=TEE_HANDLE_NULL;
    uint32_t ids[]={TEE_STORAGE_PRIVATE_RPMB,TEE_STORAGE_PRIVATE_REE};
    TEE_Result rc=TEE_ERROR_ITEM_NOT_FOUND;
    TEE_Result opened_rc[2]={TEE_ERROR_ITEM_NOT_FOUND,TEE_ERROR_ITEM_NOT_FOUND};
    /* Keep an existing record, even if a higher-priority storage becomes
       available later. Do not write a probe before looking for old state. */
    for(unsigned i=0;i<2;++i){
        STORE_ID=ids[i];storageKind=i+1;
        rc=TEE_OpenPersistentObject(STORE_ID,name,sizeof(name)-1,TEE_DATA_FLAG_ACCESS_READ,&h);
        opened_rc[i]=rc;
        if(rc==TEE_SUCCESS)break;
        if(!unavailable(rc))return rc;
    }
    if(rc!=TEE_SUCCESS){
        int uncertain=0;
        for(unsigned i=0;i<2;++i){
            if(opened_rc[i]==TEE_ERROR_STORAGE_NOT_AVAILABLE){uncertain=1;continue;}
            if(opened_rc[i]==TEE_ERROR_NOT_SUPPORTED)continue;
            int can_fallback=0;
            rc=probe_storage(ids[i],&can_fallback);
            if(rc==TEE_SUCCESS){storageKind=i+1;STORE_ID=ids[i];return TEE_SUCCESS;}
            if(!can_fallback)return rc;
            if(rc==TEE_ERROR_STORAGE_NOT_AVAILABLE)uncertain=1;
        }
        storageKind=STORE_ID=0;
        /* No provisionable backend. A recognized hardware binding on the
           host still prevents a transition to software. Ambiguous failures
           are reported distinctly from an absent implementation. */
        return uncertain?TEE_ERROR_STORAGE_NOT_AVAILABLE:TEE_ERROR_ITEM_NOT_FOUND;
    }
    cold=storageKind==2;
    size_t n=0;
    rc=TEE_ReadObjectData(h,&saved,sizeof(saved),&n);
    TEE_CloseObject(h);
    if(rc!=TEE_SUCCESS||n!=sizeof(saved)||saved.version!=5||saved.rpc[127]||saved.bound>1)
        return TEE_ERROR_BAD_STATE;
    /* Secure timer continuity is unknown after a TA reload. Charge the
       full outstanding interval, never elapsed Linux wall time. */
    loaded=1;started=now();return TEE_SUCCESS;
}
void TA_DestroyEntryPoint(void){TEE_MemFill(&saved,0,sizeof(saved));}
TEE_Result TA_OpenSessionEntryPoint(uint32_t typ,TEE_Param p[4],void **ctx) {
    (void)p;
    if(opened||typ!=T(N,N,N))return DENY;
    TEE_Identity id;
    if(TEE_GetPropertyAsIdentity(TEE_PROPSET_CURRENT_CLIENT,"gpd.client.identity",&id)!=TEE_SUCCESS||
       id.login!=TEE_LOGIN_USER||
       (loaded&&TEE_MemCompare(&id.uuid,&saved.client,sizeof(id.uuid))))return DENY;
    caller=id.uuid;
    cancel_recovery();anchored=0;opened=1;ready=ticket=matched=0;*ctx=&saved;return TEE_SUCCESS;
}
void TA_CloseSessionEntryPoint(void *ctx){
    (void)ctx;cancel_recovery();anchored=0;discard();opened=ready=ticket=matched=0;
}
TEE_Result TA_InvokeCommandEntryPoint(void *ctx,uint32_t cmd,uint32_t typ,TEE_Param p[4]){
    if(ctx!=&saved||!opened)return DENY;
    if(cmd==OCU_RECOVERY_CHALLENGE||cmd==OCU_RECOVERY_PROVE||cmd==OCU_RECOVERY_ERASE)
        return recovery(cmd,typ,p);
    cancel_recovery();
    /* Read-only confirmation for an orphaned host binding. Never treat a
       failed open, different storage or a provisioned record as empty. */
    if(cmd==OCU_RECOVERY_EMPTY){
        if(typ!=T(VI,N,N)||loaded||ready||!storageKind||
           p[0].value.a!=storageKind||p[0].value.b!=0)return DENY;
        const uint32_t ids[]={TEE_STORAGE_PRIVATE_RPMB,TEE_STORAGE_PRIVATE_REE};
        for(unsigned i=0;i<2;++i){
            TEE_ObjectHandle h=TEE_HANDLE_NULL;
            TEE_Result rc=TEE_OpenPersistentObject(ids[i],name,sizeof(name)-1,
                                                    TEE_DATA_FLAG_ACCESS_READ,&h);
            if(rc==TEE_SUCCESS){TEE_CloseObject(h);return DENY;}
            if(rc==TEE_ERROR_NOT_SUPPORTED&&ids[i]!=STORE_ID)continue;
            if(rc!=TEE_ERROR_ITEM_NOT_FOUND)return DENY;
        }
        return TEE_SUCCESS;
    }
    // The existing physical-reset and migration commands are only available
    // after normal authenticated anchor verification in this session.
    if(cmd==0x1014&&saved.bound&&!anchored)return DENY;
    struct record r=saved;
    TEE_Result result=command(cmd,typ,p,&r);
    if(cmd==TZ_CMD_VERSION&&result==TEE_SUCCESS)p[0].value.a=7;
    if(cmd==TZ_CMD_ANCHOR)anchored=result==TEE_SUCCESS&&saved.bound;
    if(cmd==0x1014)anchored=0;
    TEE_MemFill(&r,0,sizeof(r));return result;
}
