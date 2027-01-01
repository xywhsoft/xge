/* Auto-batched shapes precede any sprites still in the command queue.
 * A new shape may extend the batch only while there are no intervening
 * sprites. Drain on the graphics thread, never on a sprite producer, and
 * do not force a driver glFlush for a change of primitive type. */
static int __xgePrepareGeometryDraw(bool bAppendShape)
{
	int iRet;
	int iPending;

	/* CPU-only geometry must not consume commands destined for the render thread. */
	if ( g_xge.bGraphicsRunning == 0 ) {
		return XGE_OK;
	}
	__xgeRenderCommandLock();
	iPending = g_xge.iRenderCommandCount;
	__xgeRenderCommandUnlock();
	if ( bAppendShape && (iPending == 0) ) {
		return XGE_OK;
	}
	iRet = __xgeShapeAutoBatchFlush();
	if ( (iRet != XGE_OK) || (iPending == 0) ) {
		return iRet;
	}
	(void)xgeTextureUploadFlush();
	return __xgeRenderCommandFlush();
}
