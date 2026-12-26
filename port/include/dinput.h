// The part of DirectInput 8 that the game uses for joysticks, wheels and their forces. Names, values and layouts are those of the public interface.
#ifndef PORT_DINPUT_H
#define PORT_DINPUT_H

#include <windows.h>

#define DI8DEVCLASS_GAMECTRL 4
#define DI8DEVTYPE_DRIVING 0x16
#define DI8DEVTYPE_GAMEPAD 0x15
#define DI8DEVTYPE_JOYSTICK 0x14
#define DIAH_ERROR 0x80000000
#define DIAH_UNMAPPED 0
#define DIAXIS_DRIVINGR_ACCEL_AND_BRAKE 0x1014A04
#define DIAXIS_DRIVINGR_ACCELERATE 0x1039202
#define DIAXIS_DRIVINGR_BRAKE 0x1041203
#define DIAXIS_DRIVINGR_STEER 0x1008A01
#define DIBUTTON_ANY(instance) (0xFF004400 | (instance))
#define DIBUTTON_DRIVINGR_BOOST 0x1004408
#define DIBUTTON_DRIVINGR_BRAKE 0x1004C04
#define DIBUTTON_DRIVINGR_PAUSE 0x10044FC
#define DIBUTTON_DRIVINGR_SHIFTDOWN 0x1000C02
#define DIBUTTON_DRIVINGR_SHIFTUP 0x1000C01
#define DIBUTTON_DRIVINGR_VIEW 0x1001C03
#define DIDBAM_HWDEFAULTS 4
#define DIDFT_ALL 0
#define DIDFT_AXIS 3
#define DIDOI_FFACTUATOR 1
#define DIEB_NOTRIGGER 0xFFFFFFFF
#define DIEDFL_ATTACHEDONLY 1
#define DIEFF_CARTESIAN 0x10
#define DIEFF_OBJECTOFFSETS 2
#define DIEGES_PLAYING 1
#define DIENUM_CONTINUE 1
#define DIENUM_STOP 0
#define DIEP_DIRECTION 0x40
#define DIEP_TYPESPECIFICPARAMS 0x100
#define DI_FFNOMINALMAX 0x2710
#define DIJOFS_X 0
#define DIJOFS_Y 4
#define DI_OK 0
#define DIPH_BYID 2
#define DIPH_DEVICE 0
#define DIPROPAUTOCENTER_OFF 0
#define DIPROPAUTOCENTER_ON 1
#define DISCL_EXCLUSIVE 1
#define DISCL_FOREGROUND 4
#define DISFFC_SETACTUATORSOFF 0x20
#define DISFFC_SETACTUATORSON 0x10
#define DIVIRTUAL_DRIVING_RACE 0x1000000
#define DIERR_INPUTLOST ((HRESULT)0x8007001E)
#define DIERR_NOTACQUIRED ((HRESULT)0x8007000C)
#define GET_DIDEVICE_TYPE(type) LOBYTE(type)
#define DIDFT_GETINSTANCE(n) LOWORD((n) >> 8)

extern "C" const GUID IID_IDirectInput8A;
extern "C" const GUID GUID_XAxis;
extern "C" const GUID GUID_YAxis;
extern "C" const GUID GUID_ZAxis;
extern "C" const GUID GUID_RxAxis;
extern "C" const GUID GUID_RyAxis;
extern "C" const GUID GUID_RzAxis;
extern "C" const GUID GUID_Slider;
extern "C" const GUID GUID_Button;
extern "C" const GUID GUID_ConstantForce;
extern "C" const GUID GUID_Square;
extern "C" const GUID GUID_Sine;
extern "C" const GUID GUID_Triangle;
extern "C" const GUID GUID_SawtoothUp;
extern "C" const GUID GUID_SawtoothDown;
extern "C" const GUID GUID_Spring;
extern "C" const GUID GUID_Damper;

struct DIOBJECTDATAFORMAT { const GUID *pguid; DWORD dwOfs, dwType, dwFlags; };
struct DIDATAFORMAT { DWORD dwSize, dwObjSize, dwFlags, dwDataSize, dwNumObjs; DIOBJECTDATAFORMAT *rgodf; };
struct DIJOYSTATE2
{
	LONG lX, lY, lZ, lRx, lRy, lRz, rglSlider[2];
	DWORD rgdwPOV[4];
	BYTE rgbButtons[128];
	LONG lVX, lVY, lVZ, lVRx, lVRy, lVRz, rglVSlider[2], lAX, lAY, lAZ, lARx, lARy, lARz, rglASlider[2], lFX, lFY, lFZ, lFRx, lFRy, lFRz, rglFSlider[2];
};
struct DIDEVICEOBJECTINSTANCEA
{
	DWORD dwSize;
	GUID guidType;
	DWORD dwOfs, dwType, dwFlags;
	CHAR tszName[MAX_PATH];
	DWORD dwFFMaxForce, dwFFForceResolution;
	WORD wCollectionNumber, wDesignatorIndex, wUsagePage, wUsage;
	DWORD dwDimension;
	WORD wExponent, wReportId;
};
struct DIDEVICEINSTANCEA { DWORD dwSize; GUID guidInstance, guidProduct; DWORD dwDevType; CHAR tszInstanceName[MAX_PATH], tszProductName[MAX_PATH]; GUID guidFFDriver; WORD wUsagePage, wUsage; };
struct DIDEVCAPS { DWORD dwSize, dwFlags, dwDevType, dwAxes, dwButtons, dwPOVs, dwFFSamplePeriod, dwFFMinTimeResolution, dwFirmwareRevision, dwHardwareRevision, dwFFDriverVersion; };
struct DIENVELOPE { DWORD dwSize, dwAttackLevel, dwAttackTime, dwFadeLevel, dwFadeTime; };
struct DIEFFECT
{
	DWORD dwSize, dwFlags, dwDuration, dwSamplePeriod, dwGain, dwTriggerButton, dwTriggerRepeatInterval, cAxes;
	DWORD *rgdwAxes;
	LONG *rglDirection;
	DIENVELOPE *lpEnvelope;
	DWORD cbTypeSpecificParams;
	void *lpvTypeSpecificParams;
	DWORD dwStartDelay;
};
struct DICONDITION { LONG lOffset, lPositiveCoefficient, lNegativeCoefficient; DWORD dwPositiveSaturation, dwNegativeSaturation; LONG lDeadBand; };
struct DIPERIODIC { DWORD dwMagnitude; LONG lOffset; DWORD dwPhase, dwPeriod; };
struct DICONSTANTFORCE { LONG lMagnitude; };
struct DIPROPHEADER { DWORD dwSize, dwHeaderSize, dwObj, dwHow; };
struct DIPROPRANGE { DIPROPHEADER diph; LONG lMin, lMax; };
struct DIPROPDWORD { DIPROPHEADER diph; DWORD dwData; };
struct DIACTIONA { UINT_PTR uAppData; DWORD dwSemantic, dwFlags; union { LPCSTR lptszActionName; UINT uResIdString; }; GUID guidInstance; DWORD dwObjID, dwHow; };
struct DIACTIONFORMATA
{
	DWORD dwSize, dwActionSize, dwDataSize, dwNumActions;
	DIACTIONA *rgoAction;
	GUID guidActionMap;
	DWORD dwGenre, dwBufferSize;
	LONG lAxisMin, lAxisMax;
	HINSTANCE hInstString;
	FILETIME ftTimeStamp;
	DWORD dwCRC;
	CHAR tszActionMap[MAX_PATH];
};
typedef DIDEVICEINSTANCEA DIDEVICEINSTANCE;
typedef const DIDEVICEINSTANCEA *LPCDIDEVICEINSTANCE;
typedef DIDEVICEOBJECTINSTANCEA DIDEVICEOBJECTINSTANCE;
typedef const DIDEVICEOBJECTINSTANCEA *LPCDIDEVICEOBJECTINSTANCE;
typedef DIACTIONA DIACTION;
typedef DIACTIONFORMATA DIACTIONFORMAT;
typedef BOOL (CALLBACK *LPDIENUMDEVICESCALLBACK)(LPCDIDEVICEINSTANCE instance, LPVOID context);
typedef BOOL (CALLBACK *LPDIENUMDEVICEOBJECTSCALLBACK)(LPCDIDEVICEOBJECTINSTANCE instance, LPVOID context);

// The original passes the number of a property as the address of a GUID, here it is the number
enum DIPROPERTY { DIPROP_RANGE = 4, DIPROP_DEADZONE = 5, DIPROP_SATURATION = 6, DIPROP_FFGAIN = 7, DIPROP_AUTOCENTER = 9 };

struct IDirectInputEffect : IUnknown
{
	virtual HRESULT SetParameters(const DIEFFECT *effect, DWORD flags) = 0;
	virtual HRESULT Start(DWORD iterations, DWORD flags) = 0;
	virtual HRESULT Stop() = 0;
	virtual HRESULT GetEffectStatus(DWORD *status) = 0;
	virtual HRESULT Unload() = 0;
};
struct IDirectInputDevice8 : IUnknown
{
	virtual HRESULT GetCapabilities(DIDEVCAPS *caps) = 0;
	virtual HRESULT EnumObjects(LPDIENUMDEVICEOBJECTSCALLBACK callback, LPVOID context, DWORD flags) = 0;
	virtual HRESULT GetProperty(DIPROPERTY property, DIPROPHEADER *header) = 0;
	virtual HRESULT SetProperty(DIPROPERTY property, const DIPROPHEADER *header) = 0;
	virtual HRESULT Acquire() = 0;
	virtual HRESULT Unacquire() = 0;
	virtual HRESULT Poll() = 0;
	virtual HRESULT GetDeviceState(DWORD size, LPVOID data) = 0;
	virtual HRESULT SetDataFormat(const DIDATAFORMAT *format) = 0;
	virtual HRESULT SetCooperativeLevel(HWND window, DWORD flags) = 0;
	virtual HRESULT GetObjectInfo(DIDEVICEOBJECTINSTANCEA *instance, DWORD object, DWORD how) = 0;
	virtual HRESULT GetDeviceInfo(DIDEVICEINSTANCEA *instance) = 0;
	virtual HRESULT CreateEffect(REFGUID guid, const DIEFFECT *effect, IDirectInputEffect **result, IUnknown *outer) = 0;
	virtual HRESULT SendForceFeedbackCommand(DWORD flags) = 0;
	virtual HRESULT BuildActionMap(DIACTIONFORMATA *format, LPCSTR user, DWORD flags) = 0;
	virtual HRESULT SetActionMap(DIACTIONFORMATA *format, LPCSTR user, DWORD flags) = 0;
};
struct IDirectInput8 : IUnknown
{
	virtual HRESULT CreateDevice(REFGUID guid, IDirectInputDevice8 **device, IUnknown *outer) = 0;
	virtual HRESULT EnumDevices(DWORD type, LPDIENUMDEVICESCALLBACK callback, LPVOID context, DWORD flags) = 0;
};
typedef IDirectInput8 *LPDIRECTINPUT8;
typedef IDirectInputDevice8 *LPDIRECTINPUTDEVICE8;
typedef IDirectInputEffect *LPDIRECTINPUTEFFECT;

#define IID_IDirectInput8 IID_IDirectInput8A
extern "C" HRESULT DirectInput8Create(HINSTANCE instance, DWORD version, REFIID id, LPVOID *out, IUnknown *outer);

#endif
