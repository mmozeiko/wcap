// OpenGL part of the in-game timer: same box, mark and clean patch as Direct3D 9. Included by wcap_dx11.c after dx9.h.
// The clean pixels are read back right before the swap (the game waits for the GPU for this small copy), the box is
// uploaded to our own texture and blitted over the back buffer. Every piece of state that is touched is restored.
typedef BOOL (WINAPI* SwapGLFn)(HDC);
static SwapGLFn gSwapWgl, gSwapGdi;

typedef void (APIENTRY* GetIntFn)(unsigned, int*);
typedef void (APIENTRY* EnumFn)(unsigned);
typedef unsigned char (APIENTRY* IsOnFn)(unsigned);
typedef void (APIENTRY* GenFn)(int, unsigned*);
typedef void (APIENTRY* BindFn)(unsigned, unsigned);
typedef void (APIENTRY* TexImageFn)(unsigned, int, int, int, int, int, unsigned, unsigned, const void*);
typedef void (APIENTRY* ReadPixelsFn)(int, int, int, int, unsigned, unsigned, void*);
typedef void (APIENTRY* PixelStoreFn)(unsigned, int);
typedef void (APIENTRY* FboTexFn)(unsigned, unsigned, unsigned, unsigned, int);
typedef void (APIENTRY* BlitFn)(int, int, int, int, int, int, int, int, unsigned, unsigned);
typedef HGLRC (WINAPI* CurrentFn)(void);
typedef HDC (WINAPI* CurrentDcFn)(void);
typedef PROC (WINAPI* GetProcFn)(LPCSTR);

static struct
{
	GetIntFn GetIntegerv; EnumFn Enable, Disable, ReadBuffer, DrawBuffer; IsOnFn IsEnabled;
	GenFn GenTextures; BindFn BindTexture; TexImageFn TexImage2D; ReadPixelsFn ReadPixels; PixelStoreFn PixelStorei;
	CurrentFn Context; CurrentDcFn Dc; GetProcFn Proc;
}
G;
static struct
{
	HGLRC Context;          // our objects belong to this one
	GenFn GenFramebuffers; BindFn BindFramebuffer, BindBuffer; FboTexFn FramebufferTexture; BlitFn Blit;
	unsigned Texture, Fbo;
}
O;

static int InitGL(HGLRC Context)
{
	if (O.Context == Context) return O.Blit != NULL;
	ZeroMemory(&O, sizeof(O)); // objects of an old context are left to it
	O.Context = Context;
	O.GenFramebuffers = (GenFn)(void*)G.Proc("glGenFramebuffers");
	O.BindFramebuffer = (BindFn)(void*)G.Proc("glBindFramebuffer");
	O.BindBuffer = (BindFn)(void*)G.Proc("glBindBuffer");
	O.FramebufferTexture = (FboTexFn)(void*)G.Proc("glFramebufferTexture2D");
	BlitFn Blit = (BlitFn)(void*)G.Proc("glBlitFramebuffer");
	if (!O.GenFramebuffers || !O.BindFramebuffer || !O.BindBuffer || !O.FramebufferTexture || !Blit)
	{
		Log("OpenGL: no framebuffer functions, keeping the timer window");
		return 0;
	}
	int Old = 0;
	G.GetIntegerv(0x8069, &Old); // TEXTURE_BINDING_2D
	G.GenTextures(1, &O.Texture);
	G.BindTexture(0x0DE1, O.Texture);
	int Unpack = 0;
	G.GetIntegerv(0x88EF, &Unpack);
	O.BindBuffer(0x88EC, 0);
	G.TexImage2D(0x0DE1, 0, 0x8058, 1056, 152, 0, 0x80E1, 0x1401, NULL);
	O.BindBuffer(0x88EC, (unsigned)Unpack);
	G.BindTexture(0x0DE1, (unsigned)Old);
	O.GenFramebuffers(1, &O.Fbo);
	int Read = 0;
	G.GetIntegerv(0x8CAA, &Read);
	O.BindFramebuffer(0x8CA8, O.Fbo);
	O.FramebufferTexture(0x8CA8, 0x8CE0, 0x0DE1, O.Texture, 0);
	O.BindFramebuffer(0x8CA8, (unsigned)Read);
	O.Blit = Blit;
	return 1;
}

static void DrawGL(HDC Dc)
{
	static uint32_t Box[1056 * 152], Out[1056 * 152], Clean[1056 * 152];
	static uint32_t High, Used, DrawH;
	static unsigned Shown;
	static uint32_t ShownW;

	HGLRC Context = G.Context();
	HWND Window = WindowFromDC(Dc);
	if (!Context || !Window || G.Dc() != Dc) return;

	uint32_t W = 0, H = 0;
	RECT Own;
	if (!Client9(Window, &W, &H) || !GetClientRect(Window, &Own)) return;
	if (W < 640 || H < 360) return;
	int Samples = 0;
	int DrawFbo = 0, ReadFbo = 0;
	G.GetIntegerv(0x80A8, &Samples); // SAMPLE_BUFFERS
	G.GetIntegerv(0x8CA6, &DrawFbo);
	G.GetIntegerv(0x8CAA, &ReadFbo);
	{
		static uint32_t Last[3];
		if (Last[0] != W || Last[1] != H || Last[2] != (uint32_t)Samples)
		{
			Last[0] = W; Last[1] = H; Last[2] = (uint32_t)Samples;
			Log("OpenGL: window %ux%u, the game sees %ldx%ld, sample buffers %d%s", W, H, Own.right, Own.bottom, Samples,
				(uint32_t)Own.right != W || (uint32_t)Own.bottom != H ? ": stretched by Windows, not drawing" : "");
		}
	}
	// no Announce in these cases: wcap keeps its own timer window
	if ((uint32_t)Own.right != W || (uint32_t)Own.bottom != H) return;
	if (!InitGL(Context)) return;
	O.BindFramebuffer(0x8CA9, 0); // sample buffers of the window itself, not of the game's own target
	G.GetIntegerv(0x80A8, &Samples);
	O.BindFramebuffer(0x8CA9, (unsigned)DrawFbo);
	if (Samples) return; // a blit into a multisampled window is not possible

	Swap S = { .W = W, .H = H, .Scale = 48, .BoxH = 152, .BoxW = W - 16 < 1056 ? W - 16 : 1056 };
	Announce();
	Update_State(GetTickCount64());
	if (!gVisible) { High = 0; return; }
	if (Shown != gVersion || ShownW != W)
	{
		Used = Draw_Text(&S, Box, gText);
		DrawH = S.DrawH; Shown = gVersion; ShownW = W;
	}
	uint32_t Round = (Used + 63) & ~63u;
	if (Round > High) High = Round;
	if (High > S.BoxW) High = S.BoxW;
	S.DrawH = DrawH;

	const uint32_t MarkMin = 2 * WCAP_MARK_X + 2 * WCAP_MARK_CELLS;
	uint32_t BoxW = Used;
	if ((gCorner & 1) && BoxW < MarkMin) BoxW = MarkMin;
	if (BoxW > High) BoxW = High;
	const uint32_t Shift = gCorner & 1 ? High - BoxW : 0;
	const uint32_t MarkAt = gCorner & 1 ? BoxW - MarkMin : 0;
	uint32_t Margin = gClientW ? (uint32_t)(((uint64_t)gMargin * W + gClientW / 2) / gClientW) : gMargin;
	if (Margin > W - High) Margin = W - High;
	if (Margin > H - DrawH) Margin = H - DrawH;
	S.X = gCorner & 1 ? W - High - Margin : Margin;
	S.Y = gCorner & 2 ? H - DrawH - Margin : Margin;

	// save the state
	static const unsigned Store[10] = { 0x0D05, 0x0D02, 0x0D03, 0x0D04, 0x0D00, 0x0CF5, 0x0CF2, 0x0CF3, 0x0CF4, 0x0CF0 };
	static const int Plain[10] = { 4, 0, 0, 0, 0, 4, 0, 0, 0, 0 };
	int Saved[10], Pack = 0, Unpack = 0, Texture = 0, ReadBuf = 0, DrawBuf = 0;
	for (int i = 0; i < 10; i++) { G.GetIntegerv(Store[i], &Saved[i]); G.PixelStorei(Store[i], Plain[i]); }
	G.GetIntegerv(0x88ED, &Pack);
	G.GetIntegerv(0x88EF, &Unpack);
	G.GetIntegerv(0x8069, &Texture);
	const int Scissor = G.IsEnabled(0x0C11), Srgb = G.IsEnabled(0x8DB9);
	G.Disable(0x0C11);
	G.Disable(0x8DB9);
	O.BindBuffer(0x88EB, 0);
	O.BindBuffer(0x88EC, 0);
	O.BindFramebuffer(0x8CA8, 0);
	G.GetIntegerv(0x0C02, &ReadBuf);
	G.ReadBuffer(0x0405); // BACK

	// clean pixels first (OpenGL counts rows from the bottom)
	const int Bottom = (int)(H - S.Y - DrawH);
	G.ReadPixels((int)S.X, Bottom, (int)High, (int)DrawH, 0x80E1, 0x1401, Clean);
	for (uint32_t y = 0; y < DrawH; y++)
		for (uint32_t x = 0; x < High; x++) gPixels[y * High + x] = Clean[(DrawH - 1 - y) * High + x] | 0xFF000000u;
	LARGE_INTEGER Time; QueryPerformanceCounter(&Time);
	const uint64_t Stamp = ++gStamp;
	Publish_Pixels(S, High, DrawH, (uint64_t)Time.QuadPart, (uint32_t)Stamp);

	for (uint32_t y = 0; y < DrawH; y++) memcpy(Out + y * S.BoxW, Box + y * S.BoxW, BoxW * 4);
	if (gClean) Mark_Write(Out + MarkAt, S.BoxW, (uint32_t)Stamp);
	G.BindTexture(0x0DE1, O.Texture);
	G.PixelStorei(0x0CF2, (int)S.BoxW); // UNPACK_ROW_LENGTH
	typedef void (APIENTRY* SubFn)(unsigned, int, int, int, int, int, unsigned, unsigned, const void*);
	static SubFn Sub;
	if (!Sub) Sub = (SubFn)(void*)GetProcAddress(GetModuleHandleW(L"opengl32.dll"), "glTexSubImage2D");
	Sub(0x0DE1, 0, 0, 0, (int)BoxW, (int)DrawH, 0x80E1, 0x1401, Out);

	O.BindFramebuffer(0x8CA8, O.Fbo);
	O.BindFramebuffer(0x8CA9, 0);
	G.GetIntegerv(0x0C01, &DrawBuf);
	G.DrawBuffer(0x0405);
	const int Left = (int)(S.X + Shift);
	// the texture has the top row first: the destination is flipped
	O.Blit(0, 0, (int)BoxW, (int)DrawH, Left, Bottom + (int)DrawH, Left + (int)BoxW, Bottom, 0x4000, 0x2600);

	// restore
	G.DrawBuffer((unsigned)DrawBuf);
	O.BindFramebuffer(0x8CA8, 0);
	G.ReadBuffer((unsigned)ReadBuf);
	O.BindFramebuffer(0x8CA8, (unsigned)ReadFbo);
	O.BindFramebuffer(0x8CA9, (unsigned)DrawFbo);
	G.BindTexture(0x0DE1, (unsigned)Texture);
	O.BindBuffer(0x88EB, (unsigned)Pack);
	O.BindBuffer(0x88EC, (unsigned)Unpack);
	if (Scissor) G.Enable(0x0C11);
	if (Srgb) G.Enable(0x8DB9);
	for (int i = 0; i < 10; i++) G.PixelStorei(Store[i], Saved[i]);
}

// gInside also keeps the DXGI hooks quiet when the driver presents OpenGL through DXGI
static BOOL WINAPI Hook_SwapWgl(HDC Dc)
{
	if (!gInside++) DrawGL(Dc);
	BOOL Ok = gSwapWgl(Dc);
	gInside--;
	return Ok;
}

static BOOL WINAPI Hook_SwapGdi(HDC Dc)
{
	if (!gInside++) DrawGL(Dc);
	BOOL Ok = gSwapGdi(Dc);
	gInside--;
	return Ok;
}

static void SetupGL(void)
{
	HMODULE Dll = GetModuleHandleW(L"opengl32.dll");
	if (!Dll) return;
#define GL_GET(Field, Type, Name) G.Field = (Type)(void*)GetProcAddress(Dll, Name); if (!G.Field) return
	GL_GET(GetIntegerv, GetIntFn, "glGetIntegerv");
	GL_GET(Enable, EnumFn, "glEnable");
	GL_GET(Disable, EnumFn, "glDisable");
	GL_GET(IsEnabled, IsOnFn, "glIsEnabled");
	GL_GET(ReadBuffer, EnumFn, "glReadBuffer");
	GL_GET(DrawBuffer, EnumFn, "glDrawBuffer");
	GL_GET(GenTextures, GenFn, "glGenTextures");
	GL_GET(BindTexture, BindFn, "glBindTexture");
	GL_GET(TexImage2D, TexImageFn, "glTexImage2D");
	GL_GET(ReadPixels, ReadPixelsFn, "glReadPixels");
	GL_GET(PixelStorei, PixelStoreFn, "glPixelStorei");
	GL_GET(Context, CurrentFn, "wglGetCurrentContext");
	GL_GET(Dc, CurrentDcFn, "wglGetCurrentDC");
	GL_GET(Proc, GetProcFn, "wglGetProcAddress");
#undef GL_GET
	MH_STATUS s = MH_Initialize();
	if (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) return;
	void* Wgl = (void*)GetProcAddress(Dll, "wglSwapBuffers");
	void* Gdi = (void*)GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "SwapBuffers");
	int A = Wgl && Hook9(Wgl, (void*)Hook_SwapWgl, (void**)&gSwapWgl);
	int B = Gdi && Hook9(Gdi, (void*)Hook_SwapGdi, (void**)&gSwapGdi);
	Log("OpenGL hooks: wglSwapBuffers %d, SwapBuffers %d", A, B);
}
