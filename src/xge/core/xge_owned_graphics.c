/* Native owned allocation, not a language bridge. Admission covers creation
 * itself, including allocation/error callbacks, and transfers to the record
 * on success. Ordinary updates/draws keep their original native entry points. */
static void* __xgeOwnedGraphicsAllocateKind(size_t bytes,int* result,bool font)
{
    *result=__xgeGraphicsOwnerAcquireKind(&g_xgeGraphicsLifetime,font);
    if(*result!=XGE_OK)return NULL;
    void* record=xrtCalloc(1,bytes);
    if(!record){(void)__xgeGraphicsOwnerReleaseKind(&g_xgeGraphicsLifetime,font);*result=XGE_ERROR_OUT_OF_MEMORY;}
    return record;
}
static void* __xgeOwnedGraphicsAllocate(size_t bytes,int* result)
{return __xgeOwnedGraphicsAllocateKind(bytes,result,false);}
#define XGE_OWNED_GRAPHICS_FINISH(Output,Record,Result,Release,Mark) do { \
    if((Result)!=XGE_OK){Release(Record);xrtFree(Record); \
        (void)__xgeGraphicsOwnerRelease(&g_xgeGraphicsLifetime);return (Result);} \
    Mark;*(Output)=(Record);return XGE_OK; \
} while(0)

#if XGE_ENABLE_SVG
int xgeSvgTextureLoadExOwned(xge_texture* out,const char* uri,int width,int height,uint32_t flags)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    if(!uri || width<=0 || height<=0 || (flags&XGE_TEXTURE_COMPRESS_MASK)==XGE_TEXTURE_COMPRESS_MASK)
        return XGE_ERROR_INVALID_ARGUMENT;
    int result;xge_texture texture=__xgeOwnedGraphicsAllocate(sizeof(*texture),&result);
    if(!texture)return result;
    result=xgeSvgTextureLoadEx(texture,uri,width,height,flags);
    XGE_OWNED_GRAPHICS_FINISH(out,texture,result,xgeTextureFree,*__xgeTextureRecordOwner(texture)=1);
}
int xgeSvgTextureLoadMemoryExOwned(xge_texture* out,const void* data,int size,int width,int height,uint32_t flags)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    if(!data || size<=0 || width<=0 || height<=0 || (flags&XGE_TEXTURE_COMPRESS_MASK)==XGE_TEXTURE_COMPRESS_MASK)
        return XGE_ERROR_INVALID_ARGUMENT;
    int result;xge_texture texture=__xgeOwnedGraphicsAllocate(sizeof(*texture),&result);
    if(!texture)return result;
    result=xgeSvgTextureLoadMemoryEx(texture,data,size,width,height,flags);
    XGE_OWNED_GRAPHICS_FINISH(out,texture,result,xgeTextureFree,*__xgeTextureRecordOwner(texture)=1);
}
#endif

int xgeTextureCreateRGBAOwned(xge_texture* out,int width,int height,const void* pixels,size_t bytes)
{
    return xgeTextureCreateRGBAExOwned(out,width,height,pixels,bytes,XGE_TEXTURE_COMPRESS_LOSSLESS);
}
int xgeTextureCreateRGBAExOwned(xge_texture* out,int width,int height,const void* pixels,size_t bytes,uint32_t flags)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    if(width<=0 || height<=0 || width>INT32_MAX/4 || height>INT32_MAX/(width*4) ||
        (pixels ? bytes<(size_t)width*(size_t)height*4:bytes!=0))return XGE_ERROR_INVALID_ARGUMENT;
    int result;xge_texture texture=__xgeOwnedGraphicsAllocate(sizeof(*texture),&result);
    if(!texture)return result;
    result=xgeTextureCreateRGBAEx(texture,width,height,pixels,flags);
    XGE_OWNED_GRAPHICS_FINISH(out,texture,result,xgeTextureFree,*__xgeTextureRecordOwner(texture)=1);
}
int xgeTextureLoadMemoryOwned(xge_texture* out,const void* data,int bytes)
{
    return xgeTextureLoadMemoryExOwned(out,data,bytes,XGE_IMAGE_PREMULTIPLIED);
}
int xgeTextureLoadMemoryExOwned(xge_texture* out,const void* data,int bytes,uint32_t flags)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;int result;xge_texture texture=__xgeOwnedGraphicsAllocate(sizeof(*texture),&result);
    if(!texture)return result;
    result=xgeTextureLoadMemoryEx(texture,data,bytes,flags);
    XGE_OWNED_GRAPHICS_FINISH(out,texture,result,xgeTextureFree,*__xgeTextureRecordOwner(texture)=1);
}
int xgeTextureLoadOwned(xge_texture* out,const char* path)
{
    return xgeTextureLoadExOwned(out,path,XGE_IMAGE_PREMULTIPLIED);
}
int xgeTextureLoadExOwned(xge_texture* out,const char* path,uint32_t flags)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;int result;xge_texture texture=__xgeOwnedGraphicsAllocate(sizeof(*texture),&result);
    if(!texture)return result;
    result=xgeTextureLoadEx(texture,path,flags);
    XGE_OWNED_GRAPHICS_FINISH(out,texture,result,xgeTextureFree,*__xgeTextureRecordOwner(texture)=1);
}
int xgeTextureCreateFromImageOwned(xge_texture* out,const xge_image_t* image,uint32_t flags)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    int result;xge_texture texture=__xgeOwnedGraphicsAllocate(sizeof(*texture),&result);
    if(!texture)return result;
    result=xgeTextureCreateFromImageEx(texture,image,flags);
    XGE_OWNED_GRAPHICS_FINISH(out,texture,result,xgeTextureFree,*__xgeTextureRecordOwner(texture)=1);
}
int xgeTextureCreateYUV420POwned(xge_texture* out,int width,int height)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;int result;xge_texture texture=__xgeOwnedGraphicsAllocate(sizeof(*texture),&result);
    if(!texture)return result;
    result=xgeTextureCreateYUV420P(texture,width,height);
    XGE_OWNED_GRAPHICS_FINISH(out,texture,result,xgeTextureFree,*__xgeTextureRecordOwner(texture)=1);
}
int xgeTextureFallbackGetOwned(xge_texture* out)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    int result;xge_texture texture=__xgeOwnedGraphicsAllocate(sizeof(*texture),&result);
    if(!texture)return result;
    result=xgeTextureFallbackGet(texture);
    XGE_OWNED_GRAPHICS_FINISH(out,texture,result,xgeTextureFree,*__xgeTextureRecordOwner(texture)=1);
}
int xgeBufferCreateOwned(xge_buffer* out,int kind,int usage,const void* data,int bytes)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;int result;xge_buffer buffer=__xgeOwnedGraphicsAllocate(sizeof(*buffer),&result);
    if(!buffer)return result;
    result=xgeBufferCreate(buffer,kind,usage,data,bytes);
    XGE_OWNED_GRAPHICS_FINISH(out,buffer,result,xgeBufferFree,buffer->_bOwnsRecord=true);
}
#if XGE_ENABLE_2D
int xgeMeshCreateOwned(xge_mesh* out,const xge_vertex_t* vertices,int vertexCount,const uint16_t* indices,int indexCount,uint32_t flags)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;int result;xge_mesh mesh=__xgeOwnedGraphicsAllocate(sizeof(*mesh),&result);
    if(!mesh)return result;
    result=xgeMeshCreate(mesh,vertices,vertexCount,indices,indexCount,flags);
    XGE_OWNED_GRAPHICS_FINISH(out,mesh,result,xgeMeshFree,mesh->_bOwnsRecord=true);
}
#endif
int xgeShaderCreateOwned(xge_shader* out,const char* vertex,const char* fragment)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;int result;xge_shader shader=__xgeOwnedGraphicsAllocate(sizeof(*shader),&result);
    if(!shader)return result;
    result=xgeShaderCreate(shader,vertex,fragment);
    XGE_OWNED_GRAPHICS_FINISH(out,shader,result,xgeShaderFree,shader->_pStorageOwner=shader);
}
int xgeRenderTargetCreateOwned(xge_render_target* out,int width,int height)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;int result;xge_render_target target=__xgeOwnedGraphicsAllocate(sizeof(*target),&result);
    if(!target)return result;
    result=xgeRenderTargetCreate(target,width,height);
    XGE_OWNED_GRAPHICS_FINISH(out,target,result,xgeRenderTargetFree,
        target->_iOwnerReferences=1;((xge_texture_shadow_t*)target->tTexture.pBackend)->pTargetOwner=target);
}
int xgeRenderTargetWindowOwned(xge_render_target* out)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    int result;xge_render_target target=__xgeOwnedGraphicsAllocate(sizeof(*target),&result);
    if(!target)return result;
    result=g_xge.bInitialized ? xgeRenderTargetWindow(target):XGE_ERROR_NOT_INITIALIZED;
    XGE_OWNED_GRAPHICS_FINISH(out,target,result,xgeRenderTargetFree,target->_iOwnerReferences=1);
}
#if XGE_ENABLE_TEXT
static int __xgeOwnedFontFinish(xge_font* out,xge_font font,int result)
{
    if(result!=XGE_OK){
        xgeFontFree(font);
        xrtFree(font);
        (void)__xgeGraphicsOwnerReleaseKind(&g_xgeGraphicsLifetime,true);
        return result;
    }
    xge_font_instance_backend_t* backend=font->pBackend;
    backend->storage=XGE_FONT_STORAGE_GRAPHICS_OWNED;
    *out=font;
    return XGE_OK;
}
int xgeFontLoadOwned(xge_font* out,const char* path,float size)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;int result;xge_font font=__xgeOwnedGraphicsAllocateKind(sizeof(*font),&result,true);
    if(!font)return result;
    result=xgeFontLoad(font,path,size);
    return __xgeOwnedFontFinish(out,font,result);
}
int xgeFontLoadMemoryOwned(xge_font* out,const void* data,int bytes,float size)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;int result;xge_font font=__xgeOwnedGraphicsAllocateKind(sizeof(*font),&result,true);
    if(!font)return result;
    result=xgeFontLoadMemory(font,data,bytes,size);
    return __xgeOwnedFontFinish(out,font,result);
}
int xgeFontLoadSystemOwned(xge_font* out,const xge_system_font_desc_t* desc)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    int result;xge_font font=__xgeOwnedGraphicsAllocateKind(sizeof(*font),&result,true);
    if(!font)return result;
    result=xgeFontLoadSystem(font,desc);
    return __xgeOwnedFontFinish(out,font,result);
}
int xgeFontCreateSizedOwned(xge_font* out,xge_font source,float size)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;int result;xge_font font=__xgeOwnedGraphicsAllocateKind(sizeof(*font),&result,true);
    if(!font)return result;
    result=xgeFontCreateSized(font,source,size);
    return __xgeOwnedFontFinish(out,font,result);
}
int xgeFontCreateOwned(xge_font* out,xge_font_face face,const xge_font_instance_desc_t* desc)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;int result;xge_font font=__xgeOwnedGraphicsAllocateKind(sizeof(*font),&result,true);
    if(!font)return result;
    result=xgeFontCreate(font,face,desc);
    return __xgeOwnedFontFinish(out,font,result);
}
int xgeFontLoadXRFOwned(xge_font* out,const char* path)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;int result;xge_font font=__xgeOwnedGraphicsAllocateKind(sizeof(*font),&result,true);
    if(!font)return result;
    result=xgeFontLoadXRF(font,path);
    return __xgeOwnedFontFinish(out,font,result);
}
int xgeFontLoadXRFMemoryOwned(xge_font* out,const void* data,int bytes)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;int result;xge_font font=__xgeOwnedGraphicsAllocateKind(sizeof(*font),&result,true);
    if(!font)return result;
    result=xgeFontLoadXRFMemory(font,data,bytes);
    return __xgeOwnedFontFinish(out,font,result);
}
int xgeFontLoadCachedOwned(xge_font* out,const char* ttf,const char* xrf,float size,uint32_t first,uint32_t count)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;int result;xge_font font=__xgeOwnedGraphicsAllocateKind(sizeof(*font),&result,true);
    if(!font)return result;
    result=xgeFontLoadCached(font,ttf,xrf,size,first,count);
    return __xgeOwnedFontFinish(out,font,result);
}
int xgeFontFallbackGetOwned(xge_font* out,float size,uint32_t flags)
{
    if(!out)return XGE_ERROR_INVALID_ARGUMENT;
    *out=NULL;int result;xge_font font=__xgeOwnedGraphicsAllocateKind(sizeof(*font),&result,true);
    if(!font)return result;
    result=xgeFontFallbackGetEx(font,size,flags);
    return __xgeOwnedFontFinish(out,font,result);
}
#endif
#undef XGE_OWNED_GRAPHICS_FINISH
