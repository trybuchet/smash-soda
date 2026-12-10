#pragma once

#include <d3d11.h>
#include <dxgi.h>
#include <dxgi1_2.h>
#include <iostream>
//#include <atlbase.h>
#include <atlcomcli.h>
#include "parsec-dso.h"
#include <vector>
#include <string>
#include <mutex>
#include "Core/Config.h"
#include "WGCapture.h"
#include <locale>
#include <codecvt>

using namespace std;

class DX11
{
	class GPU
	{
	public:
		GPU(IDXGIAdapter1* adapter, DXGI_ADAPTER_DESC1 desc) : adapter(adapter), desc(desc) {}
		IDXGIAdapter1* adapter;
		DXGI_ADAPTER_DESC1 desc;
	};


public:
	enum class CaptureMethod { Auto = 0, DesktopDupl = 1, GraphicsCapture = 2 };

	void clear();
	bool recover();
	bool recover2();
	bool clearAndRecover();
	void enumGPUS();
	bool init();
	bool captureScreen(ParsecDSO *ps);
	
	vector<string> listScreens();
	void setScreen(UINT index);
	UINT getScreen();
	
	vector<string> listGPUs();
	void setGPU(size_t index);
	size_t getGPU();

	ID3D11Device* getDevice();
	ID3D11DeviceContext* getContext();
	IDXGIOutputDuplication* getDuplication();
	bool createDuplication();
	vector<uint8_t> getScreenshot(int& width, int& height);

	// Resolution scaling
	bool setTargetResolution(int width, int height);
	void getTargetResolution(int& width, int& height);
	void getNativeResolution(int& width, int& height);
	bool isScalingEnabled();
	void setLanczosEnabled(bool enabled);
	bool isLanczosEnabled() const;

	// Capture method
	void setCaptureMethod(CaptureMethod method);
	CaptureMethod getCaptureMethod() const;
	static bool isWGCSupported();

private:
	void fetchScreenList();
	vector<uint8_t> _convertTextureToBmp(ID3D11Texture2D* texture, int& width, int& height);
	bool createScaledRenderTarget(int width, int height);
	void releaseScaledRenderTarget();
	ID3D11Texture2D* scaleTexture(ID3D11Texture2D* source);

	// NoNewFrame (timeout or cursor-only update) is normal; only Failed means
	// the capture method itself is not working.
	enum class CaptureResult { Submitted, NoNewFrame, Failed };

	HMONITOR getMonitorHandle();
	bool captureScreenWGC(ParsecDSO* ps);
	CaptureResult captureScreenDupl(ParsecDSO* ps);
	void releaseHeldFrame();
	bool ensureFrameCopy(ID3D11Texture2D* source);
	void resetAutoCapture();

	mutex _mutex;

	// Windows
	HWND hwnd;

	// D3D11
	ID3D11Device* _device = nullptr;
	ID3D11DeviceContext* _context = nullptr;
	IDXGIOutputDuplication* _deskDupl = nullptr;

	D3D11_TEXTURE2D_DESC d3TexDesc, _desc;
	// Smash Soda's own copy of the latest desktop frame. The duplication surface
	// belongs to Windows and is overwritten once its frame is released.
	ID3D11Texture2D* _lAcquiredDesktopImage = nullptr;
	bool _hasFrameCopy = false;
	// The duplication frame is held until just before the next AcquireNextFrame.
	bool _frameHeld = false;
	vector<string> _screens;

	UINT _currentScreen = 0;
	size_t _currentGPU = 0;

	vector<GPU> _gpus;
	vector<string> _gpuNames;

	// Resolution scaling resources
	int _targetWidth = 0;
	int _targetHeight = 0;
	ID3D11Texture2D* _scaledTexture = nullptr;
	ID3D11RenderTargetView* _scaledRTV = nullptr;
	ID3D11ShaderResourceView* _sourceSRV = nullptr;
	ID3D11SamplerState* _samplerState = nullptr;
	ID3D11VertexShader* _vertexShader = nullptr;
	ID3D11PixelShader* _pixelShader = nullptr;
	ID3D11InputLayout* _inputLayout = nullptr;
	ID3D11Buffer* _vertexBuffer = nullptr;
	ID3D11Buffer* _lanczosParamsCB = nullptr;
	bool _scalingInitialized = false;
	bool _lanczosEnabled = true;

	// Windows Graphics Capture
	CaptureMethod _captureMethod = CaptureMethod::DesktopDupl;
	WGCapture _wgCapture;

	// Auto mode: switch to WGC only after DXGI keeps failing, then stay there
	// until the capture settings change, so the stream never mixes sources.
	bool _autoUsingWGC = false;
	int _autoDuplFailures = 0;
};


