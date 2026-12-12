// Direct all resize, input and paint messages to the isolated, DWM-cloaked
// test process. Never simulate physical input or activate a window.
using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

internal static class ResizeUI
{
    static readonly string Build = Path.GetDirectoryName(typeof(ResizeUI).Assembly.Location);
    static readonly string Ini = Path.Combine(Build, "refresh-test.ini");
    const uint Probe = 0x8000 + 17;
    static Process bench;
    static IntPtr panel;
    static int dpi;
    static string language;
    static int storedPreview;
    static string storedSettings;

    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out int pid);
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr h, int index);
    [DllImport("user32.dll")] static extern int GetDpiForWindow(IntPtr h);
    [DllImport("user32.dll")] static extern IntPtr GetDlgItem(IntPtr h, int id);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h, out Rectangle rect);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr h, ref Point p);
    [DllImport("user32.dll")] static extern bool ScreenToClient(IntPtr h, ref Point p);
    [DllImport("user32.dll")] static extern bool AdjustWindowRectExForDpi(ref Rectangle rect, int style, bool menu, int ex, int dpi);
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr h, IntPtr z, int x, int y, int w, int height, int flags);
    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [DllImport("user32.dll")] static extern bool PostMessageW(IntPtr h, uint msg, IntPtr w, IntPtr l);
    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h, int key, out int value, int size);
    [DllImport("user32.dll", CharSet=CharSet.Unicode, ExactSpelling=true)]
    static extern int GetClassNameW(IntPtr h, StringBuilder value, int length);
    [DllImport("user32.dll", ExactSpelling=true)]
    static extern IntPtr SendMessageTimeoutW(IntPtr h, uint msg, IntPtr w, IntPtr l, int flags, int ms, out IntPtr result);
    [DllImport("user32.dll", CharSet=CharSet.Unicode, ExactSpelling=true)]
    static extern IntPtr SendMessageTimeoutW(IntPtr h, uint msg, IntPtr w, StringBuilder l, int flags, int ms, out IntPtr result);

    static void Check(bool ok, string why)
    {
        if (!ok) throw new InvalidOperationException(language + " resize: " + why);
    }
    static bool Owned(IntPtr h)
    {
        int id;
        return h != IntPtr.Zero && !bench.HasExited && GetWindowThreadProcessId(h, out id) != 0 && id == bench.Id;
    }
    static int Send(uint msg, int w, int l)
    {
        IntPtr result = IntPtr.Zero;
        Check(Owned(panel) && SendMessageTimeoutW(panel,msg,new IntPtr(w),new IntPtr(l),2,4000,out result)!=IntPtr.Zero,
              "message " + msg + " timed out");
        return result.ToInt32();
    }
    static int Px(int n) { return (n*dpi+48)/96; }
    static int Pack(int x,int y) { return (x & 65535) | (y << 16); }
    static int Hit(int x,int y)
    {
        var p = new Point(Px(x), y<0 ? -Px(-y) : Px(y));
        Check(Owned(panel) && ClientToScreen(panel,ref p),"non-client coordinates");
        return Send(0x84,0,Pack(p.X,p.Y));
    }
    static void Paint(string where)
    {
        Send(Probe,0,0); // UpdateWindow on the fixture's UI thread
        int diff=Send(Probe,3,0);
        Check(diff==0,where+" left "+diff+" stale pixels");
    }
    static void Click(int x,int y)
    {
        int point=Pack(Px(x),Px(y));
        Send(0x200,0,point);
        Send(0x201,1,point);
        Send(0x202,0,point);
        Send(0x2a3,0,0);
        Paint("click "+x+","+y);
    }
    static void Resize(int w,int h)
    {
        Check(Owned(panel),"lost fixture");
        var r=new Rectangle(0,0,Px(w),Px(h));
        Check(AdjustWindowRectExForDpi(ref r,GetWindowLongW(panel,-16),false,0,dpi),"frame size");
        // A Win32 RECT stores right and bottom, not width and height.
        Check(SetWindowPos(panel,IntPtr.Zero,0,0,r.Width-r.X,r.Height-r.Y,0x16),"non-activating resize");
        Check(GetClientRect(panel,out r) && r.Width==Px(w) && r.Height==Px(h),"incorrect client dimensions");
        Paint(w+"x"+h);
    }
    static IntPtr Edit(int id)
    {
        Check(Owned(panel),"lost parent");
        var edit=GetDlgItem(panel,id);
        return Owned(edit) && (GetWindowLongW(edit,-16)&0x10000000)!=0 ? edit : IntPtr.Zero;
    }
    static void Field(int id,int x,int y,string expected,bool write=false)
    {
        var edit=Edit(id);
        var p=Point.Empty;
        Rectangle r;
        Check(edit!=IntPtr.Zero && ClientToScreen(edit,ref p) && ScreenToClient(panel,ref p) &&
              p==new Point(Px(x),Px(y)) && GetClientRect(edit,out r) &&
              r.Size==new Size(Px(id==312?137:90),Px(id==312?21:22)),"misplaced EDIT "+id+" at "+p);
        IntPtr result;
        var text=new StringBuilder(64);
        if(write) Check(SendMessageTimeoutW(edit,12,IntPtr.Zero,text.Append(expected),2,2000,out result)!=IntPtr.Zero &&
                         result!=IntPtr.Zero,"writing "+id);
        text.Clear();
        Check(SendMessageTimeoutW(edit,13,new IntPtr(text.Capacity),text,2,2000,out result)!=IntPtr.Zero &&
              text.ToString()==expected,"unexpected value of "+id+" = "+text);
    }
    static int Sample(string name)
    {
        Rectangle area;
        Check(Owned(panel),"lost sample window");
        Check(GetClientRect(panel,out area),"sample bounds");
        using(var bmp=new Bitmap(area.Width,area.Height,PixelFormat.Format24bppRgb)){
            using(var graphics=Graphics.FromImage(bmp)){
                IntPtr dc=graphics.GetHdc();
                try { Check(PrintWindow(panel,dc,1),"fixture WM_PRINT"); }
                finally { graphics.ReleaseHdc(dc); }
            }
            bmp.Save(Path.Combine(Build,"resize-"+language+"-"+name+".png"),ImageFormat.Png);
            // Exclude the section selector so a changed highlight alone cannot pass.
            int hash=0;
            for(int y=180;y<560;y+=13)for(int x=160;x<520;x+=13)
                hash=unchecked(hash*31+bmp.GetPixel(Px(x),Px(y)).ToArgb());
            return hash;
        }
    }
    static void Exercise()
    {
        string original=File.ReadAllText(Ini);
        Check((GetWindowLongW(panel,-16)&0x50000)==0x50000,"missing thick frame or maximize button");
        dpi=GetDpiForWindow(panel);
        Check(Send(Probe,21,0)==1,"begin sizing");
        Resize(530,580);
        Resize(899,700);
        Resize(900,700);
        Resize(1200,701);
        Resize(1312,752);
        Resize(680,726);
        Send(0x0232,0,0); // WM_EXITSIZEMOVE restores full resolution glass
        Paint("end sizing");
        Check(Hit(130,-12)==2 && Hit(25,30)==2 && Hit(190,30)==1 && Hit(618,30)==1,"title/header hit test");
        Click(190,30); // Overlay
        Field(312,229,187,"cpu",true);
        Click(264,82); // order
        Check(Edit(312)==IntPtr.Zero,"hidden search overlaps order");
        int order=Sample("order");
        Click(416,82);
        int position=Sample("position");
        // Drag the horizontal slider well beyond its left edge while
        // captured, then confirm the position survives a layout change.
        Send(0x201,1,Pack(Px(310),Px(524)));
        Send(0x200,1,Pack(Px(14),Px(524)));
        Check(File.ReadAllText(Ini)==original,"resize, typing or dragging saved before mouse-up");
        Send(0x202,0,Pack(Px(14),Px(524)));
        Send(0x2a3,0,0);
        Paint("motion outside the preview");
        int moved=Sample("moved");
        string movedSettings=File.ReadAllText(Ini);
        string oldSkin=language=="zh"?"1":"0";
        Check(position!=moved && movedSettings.Contains("HudX=0\r\n"),"slider not saved on release");
        Check(movedSettings.Contains("WindowSkin="+oldSkin) && movedSettings.Contains("HudSkin="+oldSkin) &&
              movedSettings.Contains("DisplayMs=0\r\nHardwareMs=1000") && !movedSettings.Contains("Language="),
              "first save lost prior skins or refresh intervals, or retained an obsolete language override");
        Resize(1312,752);
        Resize(680,726);
        Check(Sample("restored")==moved && File.ReadAllText(Ini)==movedSettings,"resize lost saved position");
        Click(568,82);
        int colors=Sample("colors");
        Check(order!=position && position!=colors && order!=colors,"compact sections did not change");
        Click(112,82);
        Field(312,229,187,"cpu");
        Resize(1312,752);
        Field(312,240,179,"cpu");
        Click(1250,30); // choose a skin, then resize with the picker still open
        Check(Edit(312)==IntPtr.Zero,"skin picker did not hide search");
        Click(1017,262);
        string midnight=movedSettings.Replace("WindowSkin="+oldSkin,"WindowSkin=2").Replace("HudSkin="+oldSkin,"HudSkin=2");
        Check(File.ReadAllText(Ini)==midnight && Edit(312)==IntPtr.Zero,"wide skin click did not save or closed the picker");
        Resize(680,726);
        Check(Edit(312)==IntPtr.Zero,"search leaked through the picker during resize");
        Click(625,86); // compact picker close
        Field(312,229,187,"cpu");
        Click(465,702); // former overlay Cancel
        Field(312,229,187,"cpu");
        Check(File.ReadAllText(Ini)==midnight,"compact skin dismissal or former Cancel reverted settings");
        Click(416,82);
        storedPreview=Sample("saved-position");
        Click(594,702); // Back
        Check(GetDlgItem(panel,312)==IntPtr.Zero && File.ReadAllText(Ini)==midnight,"Back did not preserve the overlay");

        Click(280,30); // Capture
        Field(310,510,496,"1000");
        Field(311,510,598,"1000");
        Click(152,506);
        Field(310,510,496,"250");
        Field(310,510,496,"375",true);
        Sample("compact-capture");
        Resize(1312,752);
        Field(310,1142,311,"375");
        Click(1006,571);
        Field(311,1142,561,"3000");
        Field(311,1142,561,"1750",true);
        Sample("wide-capture");
        Resize(680,726);
        Field(310,510,496,"375");
        Field(311,510,598,"1750");
        Click(473,693);
        Check(GetDlgItem(panel,310)==IntPtr.Zero,"capture did not close");
        Resize(1312,752);
        Click(445,30);
        Field(310,1142,311,"1000");
        Field(311,1142,561,"1000");
        Click(1105,719);
        Check(GetDlgItem(panel,310)==IntPtr.Zero,"wide cancel failed");
        Check(File.ReadAllText(Ini)==midnight,"Capture drafts or resizes changed the saved overlay");
        Resize(680,726);
        Click(547,30);
        storedSettings=midnight.Replace("HudVisible=1","HudVisible=0");
        Check(storedSettings!=midnight && File.ReadAllText(Ini)==storedSettings,"HUD off was not saved");
    }
    static void CheckRestart()
    {
        dpi=GetDpiForWindow(panel);
        Resize(680,726);
        Check(File.ReadAllText(Ini)==storedSettings,"startup rewrote preferences");
        Click(547,30);
        Check(File.ReadAllText(Ini)==storedSettings.Replace("HudVisible=0","HudVisible=1"),"HUD master was not restored on startup");
        Click(547,30);
        Click(190,30);Click(416,82);
        Check(Sample("reopened-position")==storedPreview,"saved skin or overlay position changed across restart");
        Send(0x100,27,0);
        Paint("Escape after restart");
        Check(GetDlgItem(panel,312)==IntPtr.Zero && File.ReadAllText(Ini)==storedSettings,"Escape changed reopened settings");
    }
    static void Run(string exe,string lang,bool restart)
    {
        language=lang;
        panel=IntPtr.Zero;
        using(bench=Process.Start(new ProcessStartInfo(exe,"--refresh-test-"+lang){
            WorkingDirectory=Directory.GetParent(Build).FullName,UseShellExecute=false,CreateNoWindow=true
        })){
            try{
                bench.WaitForInputIdle(4000);
                for(int i=0;i<120 && !bench.HasExited;i++){
                    bench.Refresh();
                    var h=bench.MainWindowHandle;
                    int cloak;
                    var cls=new StringBuilder(64);
                    if(Owned(h) && GetClassNameW(h,cls,cls.Capacity)>0 && cls.ToString()=="FrameLiteNative" &&
                       DwmGetWindowAttribute(h,14,out cloak,4)==0 && (cloak&1)!=0){panel=h;break;}
                    Thread.Sleep(25);
                }
                Check(Owned(panel),"no cloaked test panel");
                if(restart)CheckRestart();else Exercise();
            }finally{
                if(Owned(panel)){
                    // Discard any open draft on an early assertion failure.
                    PostMessageW(panel,0x100,new IntPtr(27),IntPtr.Zero);
                    PostMessageW(panel,0x100,new IntPtr(27),IntPtr.Zero);
                    PostMessageW(panel,0x10,IntPtr.Zero,IntPtr.Zero);
                }
                if(!bench.WaitForExit(4500)){bench.Kill();throw new TimeoutException("Resize fixture did not close");}
            }
            Check(bench.ExitCode==0,"unexpected fixture exit");
            Console.WriteLine("{0} at {1} DPI, {2} passed.",lang,dpi,restart?"restart persistence":"responsive controls, hit tests, immediate saves, Capture drafts and paint buffers");
        }
    }
    public static int Main()
    {
        try{
            SetProcessDpiAwarenessContext(new IntPtr(-4));
            string exe=Path.Combine(Build,"refresh-bench.exe");
            Check(Path.GetFileName(Build).Equals("build",StringComparison.OrdinalIgnoreCase) && File.Exists(exe),
                  "place both executables in build");
            byte[] before=File.Exists(Ini)?File.ReadAllBytes(Ini):null;
            try{
                foreach(string lang in new[]{"zh","en"}){
                    string settings="[Refresh]\r\nDisplayMs=0\r\nHardwareMs=1000\r\n";
                    if(lang=="zh")settings+="[HUD]\r\nHudGlass=1\r\n[Interface]\r\nWindowGlass=1\r\nLanguage=en\r\n";
                    File.WriteAllText(Ini,settings,Encoding.ASCII);
                    Run(exe,lang,false);
                    Check(File.ReadAllText(Ini)==storedSettings,"close modified saved preferences");
                    Run(exe,lang,true);
                    Check(File.ReadAllText(Ini)==storedSettings,"reopening modified saved preferences");
                }
            }finally{if(before==null)File.Delete(Ini);else File.WriteAllBytes(Ini,before);}
            return 0;
        }catch(Exception e){Console.Error.WriteLine(e);return 1;}
    }
}
