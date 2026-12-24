#nullable enable
using System;
using System.Runtime.InteropServices;

namespace Astra.UI;

public enum UIUnit : int
{
    Auto = 0,
    Px = 1,
    Percent = 2,
    Undefined = 3,
}

public enum UIDisplay : int
{
    Flex = 0,
    None = 1,
}

public enum UIPositionType : int
{
    Relative = 0,
    Absolute = 1,
}

public enum UIFlexDirection : int
{
    Column = 0,
    Row = 1,
    ColumnReverse = 2,
    RowReverse = 3,
}

public enum UIFlexWrap : int
{
    NoWrap = 0,
    Wrap = 1,
    WrapReverse = 2,
}

public enum UIAlign : int
{
    Auto = 0,
    FlexStart = 1,
    Center = 2,
    FlexEnd = 3,
    Stretch = 4,
    Baseline = 5,
    SpaceBetween = 6,
    SpaceAround = 7,
    SpaceEvenly = 8,
}

public enum UIJustify : int
{
    FlexStart = 0,
    Center = 1,
    FlexEnd = 2,
    SpaceBetween = 3,
    SpaceAround = 4,
    SpaceEvenly = 5,
}

public enum UIOverflow : int
{
    Visible = 0,
    Hidden = 1,
    Scroll = 2,
}

public enum UITextAlign : int
{
    Left = 0,
    Center = 1,
    Right = 2,
}

public enum UIPointerEvents : int
{
    Auto = 0,
    None = 1,
}

[Flags]
public enum UIStateFlags : uint
{
    None = 0,
    Hovered = 1 << 0,
    Active = 1 << 1,
    Focused = 1 << 2,
}

public enum UIEventType : int
{
    None = 0,
    PointerEnter = 1,
    PointerLeave = 2,
    PointerDown = 3,
    PointerUp = 4,
    Click = 5,
    Scroll = 6,
    Focus = 7,
    Blur = 8,
    KeyDown = 9,
    KeyUp = 10,
}

[StructLayout(LayoutKind.Sequential)]
public struct UIColor
{
    public float R;
    public float G;
    public float B;
    public float A;

    public UIColor(float r, float g, float b, float a = 1.0f)
    {
        R = r;
        G = g;
        B = b;
        A = a;
    }
}

[StructLayout(LayoutKind.Sequential)]
public struct UIValue
{
    public float Value;
    public UIUnit Unit;

    public static UIValue Px(float v) => new() { Value = v, Unit = UIUnit.Px };
    public static UIValue Percent(float v) => new() { Value = v, Unit = UIUnit.Percent };
    public static UIValue Auto => new() { Value = 0, Unit = UIUnit.Auto };
    public static UIValue Undefined => new() { Value = 0, Unit = UIUnit.Undefined };
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct UIStyleNative
{
    public int Display;
    public int PositionType;
    public int FlexDirection;
    public int FlexWrap;
    public int JustifyContent;
    public int AlignItems;
    public int AlignSelf;
    public int AlignContent;

    public float FlexGrow;
    public float FlexShrink;
    public UIValue FlexBasis;

    public UIValue Width;
    public UIValue Height;
    public UIValue MinWidth;
    public UIValue MinHeight;
    public UIValue MaxWidth;
    public UIValue MaxHeight;

    public UIValue Left;
    public UIValue Top;
    public UIValue Right;
    public UIValue Bottom;

    public UIValue MarginLeft;
    public UIValue MarginTop;
    public UIValue MarginRight;
    public UIValue MarginBottom;

    public UIValue PaddingLeft;
    public UIValue PaddingTop;
    public UIValue PaddingRight;
    public UIValue PaddingBottom;

    public float BorderLeft;
    public float BorderTop;
    public float BorderRight;
    public float BorderBottom;

    public float GapRow;
    public float GapColumn;
    public float AspectRatio;

    public UIColor BackgroundColor;
    public UIColor BackgroundColorEnd;
    public float BackgroundGradientAngle;
    public int HasGradient;
    public UIColor BorderColor;

    public float RadiusTopLeft;
    public float RadiusTopRight;
    public float RadiusBottomRight;
    public float RadiusBottomLeft;

    public float Opacity;
    public int Overflow;
    public int ZIndex;
    public int PointerEvents;
    public int Focusable;

    public UIColor TextColor;
    public float FontSize;
    public int TextAlign;
    public int WhiteSpaceNoWrap;
    public int TextOverflowEllipsis;

    public float ShadowOffsetX;
    public float ShadowOffsetY;
    public float ShadowBlur;
    public UIColor ShadowColor;

    public float TransitionDuration;
    public float TransformX;
    public float TransformY;
    public float TransformScale;

    /// <summary>CSS scale: 400 is normal, 600 and up draw bold.</summary>
    public int FontWeight;

    /// <summary>ASTRA_UI_MAX_TEXT_SHADOWS in astra_ui_abi.h.</summary>
    public const int MaxTextShadows = 8;

    /// <summary>How many text shadows are used. The first is drawn on top. See <see cref="AddTextShadow"/>.</summary>
    public int TextShadowCount;
    public fixed float TextShadowX[MaxTextShadows];
    public fixed float TextShadowY[MaxTextShadows];
    public fixed float TextShadowBlur[MaxTextShadows];
    /// <summary>R, G, B, A of each shadow. An alpha below 0 stands for the text color.</summary>
    public fixed float TextShadowColor[MaxTextShadows * 4];

    /// <summary>Adds a text shadow below the ones already there. Returns false if all <see cref="MaxTextShadows"/> are used.</summary>
    public bool AddTextShadow(float x, float y, float blur, UIColor color)
    {
        if (TextShadowCount < 0 || TextShadowCount >= MaxTextShadows)
        {
            return false;
        }
        int i = TextShadowCount++;
        TextShadowX[i] = x;
        TextShadowY[i] = y;
        TextShadowBlur[i] = blur;
        TextShadowColor[i * 4] = color.R;
        TextShadowColor[i * 4 + 1] = color.G;
        TextShadowColor[i * 4 + 2] = color.B;
        TextShadowColor[i * 4 + 3] = color.A;
        return true;
    }

    public static UIStyleNative CreateDefault()
    {
        return new UIStyleNative
        {
            Display = (int)UIDisplay.Flex,
            PositionType = (int)UIPositionType.Relative,
            FlexDirection = (int)UIFlexDirection.Column,
            FlexWrap = (int)UIFlexWrap.NoWrap,
            JustifyContent = (int)UIJustify.FlexStart,
            AlignItems = (int)UIAlign.Stretch,
            AlignSelf = (int)UIAlign.Auto,
            AlignContent = (int)UIAlign.FlexStart,
            FlexGrow = 0.0f,
            FlexShrink = 1.0f,
            FlexBasis = UIValue.Auto,
            Width = UIValue.Auto,
            Height = UIValue.Auto,
            MinWidth = UIValue.Undefined,
            MinHeight = UIValue.Undefined,
            MaxWidth = UIValue.Undefined,
            MaxHeight = UIValue.Undefined,
            Left = UIValue.Undefined,
            Top = UIValue.Undefined,
            Right = UIValue.Undefined,
            Bottom = UIValue.Undefined,
            MarginLeft = UIValue.Undefined,
            MarginTop = UIValue.Undefined,
            MarginRight = UIValue.Undefined,
            MarginBottom = UIValue.Undefined,
            PaddingLeft = UIValue.Undefined,
            PaddingTop = UIValue.Undefined,
            PaddingRight = UIValue.Undefined,
            PaddingBottom = UIValue.Undefined,
            Opacity = 1.0f,
            Overflow = (int)UIOverflow.Visible,
            PointerEvents = (int)UIPointerEvents.Auto,
            TextColor = new UIColor(1f, 1f, 1f, 1f),
            FontSize = 16.0f,
            TextAlign = (int)UITextAlign.Left,
            TransformScale = 1.0f,
            FontWeight = 400,
        };
    }
}

[StructLayout(LayoutKind.Sequential)]
public struct UILayoutRect
{
    public float X;
    public float Y;
    public float Width;
    public float Height;
    public float ContentWidth;
    public float ContentHeight;
    public float ScrollX;
    public float ScrollY;
}

[StructLayout(LayoutKind.Sequential)]
public struct UIEventNative
{
    public int Type;
    public int Button;
    public long TargetPanelId;
    public float X;
    public float Y;
    public float DeltaX;
    public float DeltaY;
    public int Keycode;
    public uint Unicode;
    public int Modifiers;
}

internal static unsafe class AstraUINativeAbi
{
    internal static readonly delegate* unmanaged[Cdecl]<int> AbiVersionFn;
    internal static readonly delegate* unmanaged[Cdecl]<ulong, long> CreateRootFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, void> DestroyRootFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, float, float, void> RootSetViewportSizeFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, byte*, void> RootSetStylesheetFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, int, void> RootSetDebugFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, byte*, byte*, void> RootSetCssVarFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, void> RootClearCssVarsFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, ulong, void> RootSetGlassMaterialFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, ulong, void> RootSetContentWarpMaterialFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, void> RootFocusPanelFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, int, void> RootSetA11yTtsFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, byte*, byte*, void> PanelSetA11yFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, byte*, void> PanelSetCursorPromptFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, int, void> RootSetWaterCursorEnabledFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, int, void> RootSetWaterCursorQualityFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long> RootGetHoveredPanelFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, byte*, int, int> RootGetHoveredCursorFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, byte*, int, int> RootGetHoveredPromptFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long> RootGetRootPanelFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long> CreatePanelFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, void> DestroyPanelFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, long, void> PanelAppendChildFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, long, int, void> PanelInsertChildFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, long, void> PanelRemoveChildFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, byte*, byte*, byte*, void> PanelSetMetaFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, UIStyleNative*, void> PanelSetStyleFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, byte*, void> PanelSetInlineCssFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, void> PanelClearInlineStyleFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, byte*, void> PanelSetTextFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, ulong, void> PanelSetTextureFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, byte*, void> PanelSetTexturePathFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, byte*, void> PanelSetFontPathFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, ulong, void> PanelSetMaterialFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, float, float, void> PanelSetScrollFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, int, int, void> PanelSetCaretFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, float, float, int> PanelHitTestCharFn;
    internal static readonly delegate* unmanaged[Cdecl]<byte*, void> ClipboardSetFn;
    internal static readonly delegate* unmanaged[Cdecl]<byte*, int, int> ClipboardGetFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, UILayoutRect*, int> PanelGetLayoutRectFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, long, uint> PanelGetStateFlagsFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, float, void> RootStepAndRenderFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, float, float, int, int> FeedMouseMoveFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, float, float, int, int, int, int> FeedMouseButtonFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, float, float, float, float, int, int> FeedMouseWheelFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, int, uint, int, int, int> FeedKeyFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, UIEventNative*, int, int> PollEventsFn;

    // ASTRA_UI_ABI_VERSION in astra_ui_abi.h. UIStyleNative has another size in other versions, so they are refused.
    internal const int ExpectedVersion = 3;

    public static int Version { get; }
    public static bool IsAvailable => Version == ExpectedVersion && CreateRootFn != null;

    static AstraUINativeAbi()
    {
        nint lib = 0;
        string? overrideDll = Environment.GetEnvironmentVariable("ASTRA_UI_NATIVE_DLL");
        if (!string.IsNullOrWhiteSpace(overrideDll) && NativeLibrary.TryLoad(overrideDll, out nint customLib))
        {
            lib = customLib;
        }
        else
        {
            lib = NativeLibrary.GetMainProgramHandle();
            if (lib == 0 || !NativeLibrary.TryGetExport(lib, "astra_ui_abi_version", out _))
            {
                lib = 0;
                foreach (string candidate in new[] { "libgodot_android.so", "libgodot_linuxbsd.so" })
                {
                    if (NativeLibrary.TryLoad(candidate, out nint loadedLib) && loadedLib != 0)
                    {
                        lib = loadedLib;
                        break;
                    }
                }
            }
        }

        if (lib == 0 || !NativeLibrary.TryGetExport(lib, "astra_ui_abi_version", out nint verAddr))
        {
            return;
        }

        var verFn = (delegate* unmanaged[Cdecl]<int>)verAddr;
        int ver = verFn();
        if (ver != ExpectedVersion)
        {
            Console.Error.WriteLine($"Astra.UI: the engine has UI ABI version {ver}, this assembly needs {ExpectedVersion}. Rebuild the older of the two; the UI stays off until then.");
            return;
        }

        if (!NativeLibrary.TryGetExport(lib, "astra_ui_create_root", out nint cRoot) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_destroy_root", out nint dRoot) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_root_set_viewport_size", out nint setVp) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_root_set_stylesheet", out nint setCss) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_root_set_debug", out nint setDbg) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_root_set_css_var", out nint setCssVar) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_root_clear_css_vars", out nint clrCssVars) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_root_get_root_panel", out nint getRootP) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_create_panel", out nint cPanel) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_destroy_panel", out nint dPanel) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_panel_append_child", out nint appChild) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_panel_insert_child", out nint insChild) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_panel_remove_child", out nint remChild) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_panel_set_meta", out nint setMeta) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_panel_set_style", out nint setStyle) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_panel_clear_inline_style", out nint clrInline) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_panel_set_text", out nint setText) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_panel_set_texture", out nint setTex) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_panel_set_texture_path", out nint setTexPath) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_panel_set_material", out nint setMat) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_panel_set_scroll", out nint setScroll) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_panel_get_layout_rect", out nint getRect) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_panel_get_state_flags", out nint getFlags) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_root_step_and_render", out nint stepRender) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_root_feed_mouse_move", out nint fMove) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_root_feed_mouse_button", out nint fBtn) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_root_feed_mouse_wheel", out nint fWheel) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_root_feed_key", out nint fKey) ||
            !NativeLibrary.TryGetExport(lib, "astra_ui_root_poll_events", out nint pollEv))
        {
            return;
        }

        AbiVersionFn = verFn;
        CreateRootFn = (delegate* unmanaged[Cdecl]<ulong, long>)cRoot;
        DestroyRootFn = (delegate* unmanaged[Cdecl]<long, void>)dRoot;
        RootSetViewportSizeFn = (delegate* unmanaged[Cdecl]<long, float, float, void>)setVp;
        RootSetStylesheetFn = (delegate* unmanaged[Cdecl]<long, byte*, void>)setCss;
        RootSetDebugFn = (delegate* unmanaged[Cdecl]<long, int, void>)setDbg;
        RootSetCssVarFn = (delegate* unmanaged[Cdecl]<long, byte*, byte*, void>)setCssVar;
        RootClearCssVarsFn = (delegate* unmanaged[Cdecl]<long, void>)clrCssVars;
        RootGetRootPanelFn = (delegate* unmanaged[Cdecl]<long, long>)getRootP;
        CreatePanelFn = (delegate* unmanaged[Cdecl]<long, long>)cPanel;
        DestroyPanelFn = (delegate* unmanaged[Cdecl]<long, long, void>)dPanel;
        PanelAppendChildFn = (delegate* unmanaged[Cdecl]<long, long, long, void>)appChild;
        PanelInsertChildFn = (delegate* unmanaged[Cdecl]<long, long, long, int, void>)insChild;
        PanelRemoveChildFn = (delegate* unmanaged[Cdecl]<long, long, long, void>)remChild;
        PanelSetMetaFn = (delegate* unmanaged[Cdecl]<long, long, byte*, byte*, byte*, void>)setMeta;
        PanelSetStyleFn = (delegate* unmanaged[Cdecl]<long, long, UIStyleNative*, void>)setStyle;
        PanelClearInlineStyleFn = (delegate* unmanaged[Cdecl]<long, long, void>)clrInline;
        PanelSetTextFn = (delegate* unmanaged[Cdecl]<long, long, byte*, void>)setText;
        PanelSetTextureFn = (delegate* unmanaged[Cdecl]<long, long, ulong, void>)setTex;
        PanelSetTexturePathFn = (delegate* unmanaged[Cdecl]<long, long, byte*, void>)setTexPath;
        PanelSetMaterialFn = (delegate* unmanaged[Cdecl]<long, long, ulong, void>)setMat;
        PanelSetScrollFn = (delegate* unmanaged[Cdecl]<long, long, float, float, void>)setScroll;
        PanelGetLayoutRectFn = (delegate* unmanaged[Cdecl]<long, long, UILayoutRect*, int>)getRect;
        PanelGetStateFlagsFn = (delegate* unmanaged[Cdecl]<long, long, uint>)getFlags;
        RootStepAndRenderFn = (delegate* unmanaged[Cdecl]<long, float, void>)stepRender;
        FeedMouseMoveFn = (delegate* unmanaged[Cdecl]<long, float, float, int, int>)fMove;
        FeedMouseButtonFn = (delegate* unmanaged[Cdecl]<long, float, float, int, int, int, int>)fBtn;
        FeedMouseWheelFn = (delegate* unmanaged[Cdecl]<long, float, float, float, float, int, int>)fWheel;
        FeedKeyFn = (delegate* unmanaged[Cdecl]<long, int, uint, int, int, int>)fKey;
        PollEventsFn = (delegate* unmanaged[Cdecl]<long, UIEventNative*, int, int>)pollEv;

        if (NativeLibrary.TryGetExport(lib, "astra_ui_root_focus_panel", out nint focusPanel))
            RootFocusPanelFn = (delegate* unmanaged[Cdecl]<long, long, void>)focusPanel;
        if (NativeLibrary.TryGetExport(lib, "astra_ui_root_set_a11y_tts", out nint setA11yTts))
            RootSetA11yTtsFn = (delegate* unmanaged[Cdecl]<long, int, void>)setA11yTts;
        if (NativeLibrary.TryGetExport(lib, "astra_ui_panel_set_a11y", out nint setA11y))
            PanelSetA11yFn = (delegate* unmanaged[Cdecl]<long, long, byte*, byte*, void>)setA11y;
        if (NativeLibrary.TryGetExport(lib, "astra_ui_panel_set_cursor_prompt", out nint setCursorPrompt))
            PanelSetCursorPromptFn = (delegate* unmanaged[Cdecl]<long, long, byte*, void>)setCursorPrompt;
        if (NativeLibrary.TryGetExport(lib, "astra_ui_panel_set_inline_css", out nint setInlineCss))
            PanelSetInlineCssFn = (delegate* unmanaged[Cdecl]<long, long, byte*, void>)setInlineCss;
        if (NativeLibrary.TryGetExport(lib, "astra_ui_root_set_water_cursor_enabled", out nint setWaterCursor))
            RootSetWaterCursorEnabledFn = (delegate* unmanaged[Cdecl]<long, int, void>)setWaterCursor;
        if (NativeLibrary.TryGetExport(lib, "astra_ui_root_set_water_cursor_quality", out nint setWaterQuality))
            RootSetWaterCursorQualityFn = (delegate* unmanaged[Cdecl]<long, int, void>)setWaterQuality;
        if (NativeLibrary.TryGetExport(lib, "astra_ui_root_get_hovered_panel", out nint getHoveredPanel))
            RootGetHoveredPanelFn = (delegate* unmanaged[Cdecl]<long, long>)getHoveredPanel;
        if (NativeLibrary.TryGetExport(lib, "astra_ui_root_get_hovered_cursor", out nint getHoveredCursor))
            RootGetHoveredCursorFn = (delegate* unmanaged[Cdecl]<long, byte*, int, int>)getHoveredCursor;
        if (NativeLibrary.TryGetExport(lib, "astra_ui_root_get_hovered_prompt", out nint getHoveredPrompt))
            RootGetHoveredPromptFn = (delegate* unmanaged[Cdecl]<long, byte*, int, int>)getHoveredPrompt;
        if (NativeLibrary.TryGetExport(lib, "astra_ui_panel_set_font_path", out nint setFontPath))
            PanelSetFontPathFn = (delegate* unmanaged[Cdecl]<long, long, byte*, void>)setFontPath;
        if (NativeLibrary.TryGetExport(lib, "astra_ui_panel_set_caret", out nint setCaret))
            PanelSetCaretFn = (delegate* unmanaged[Cdecl]<long, long, int, int, void>)setCaret;
        if (NativeLibrary.TryGetExport(lib, "astra_ui_panel_hit_test_char", out nint hitChar))
            PanelHitTestCharFn = (delegate* unmanaged[Cdecl]<long, long, float, float, int>)hitChar;
        if (NativeLibrary.TryGetExport(lib, "astra_ui_clipboard_set", out nint cbSet))
            ClipboardSetFn = (delegate* unmanaged[Cdecl]<byte*, void>)cbSet;
        if (NativeLibrary.TryGetExport(lib, "astra_ui_clipboard_get", out nint cbGet))
            ClipboardGetFn = (delegate* unmanaged[Cdecl]<byte*, int, int>)cbGet;
        if (NativeLibrary.TryGetExport(lib, "astra_ui_root_set_glass_material", out nint setGlassMat))
            RootSetGlassMaterialFn = (delegate* unmanaged[Cdecl]<long, ulong, void>)setGlassMat;
        if (NativeLibrary.TryGetExport(lib, "astra_ui_root_set_content_warp_material", out nint setWarpMat))
            RootSetContentWarpMaterialFn = (delegate* unmanaged[Cdecl]<long, ulong, void>)setWarpMat;

        Version = ver;
    }
}
