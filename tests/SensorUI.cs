// Exercise only the two cloaked windows created by our own test process.
using System;
using System.IO;
using System.Text;
using System.Threading;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

internal static class SensorUI {
    private delegate bool Visitor(IntPtr hwnd, IntPtr unused);
    [DllImport("user32.dll")] static extern bool EnumWindows(Visitor cb,IntPtr arg);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h,out int pid);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr h,StringBuilder data,int n);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h,out Rectangle rect);
    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr h,IntPtr dc,uint flags);
    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] static extern IntPtr SendMessageW(IntPtr h,uint msg,IntPtr w,IntPtr l);
    static IntPtr panel,hud;
    static double scale;
    static void Check(bool ok,string why){if(!ok)throw new Exception(why);}
    static void Discover(int id) {
        EnumWindows(delegate(IntPtr window,IntPtr unused){
            int pid;GetWindowThreadProcessId(window,out pid);
            if(pid==id){
                var cls=new StringBuilder(128);GetClassName(window,cls,128);
                if(cls.ToString()=="FrameLiteNative")panel=window;
                if(cls.ToString()=="FrameLiteOverlay")hud=window;
            }
            return true;
        },IntPtr.Zero);
    }
    static void Capture(IntPtr window,string tag){
        Rectangle r;
        Check(GetClientRect(window,out r)&&r.Width>50&&r.Height>50,"no "+tag+" window");
        using(var bmp=new Bitmap(r.Width,r.Height,PixelFormat.Format24bppRgb)){
            using(var g=Graphics.FromImage(bmp)){
                var dc=g.GetHdc();
                try {Check(PrintWindow(window,dc,1),"capture "+tag);}
                finally{g.ReleaseHdc(dc);}
            }
            bmp.Save(@"build\"+tag+".png",ImageFormat.Png);
        }
    }
    static IntPtr PointAt(int x,int y){return new IntPtr((int)(x*scale)+((int)(y*scale)<<16));}
    static void Click(int x,int y){
        var point=PointAt(x,y);
        SendMessageW(panel,0x201,new IntPtr(1),point);
        SendMessageW(panel,0x202,IntPtr.Zero,point);
    }
    static Process Start(string exe,string args,bool read){
        return Process.Start(new ProcessStartInfo(Path.GetFullPath(@"build\"+exe+".exe"),args){
            UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=read
        });
    }
    public static int Main(){
        SetProcessDpiAwarenessContext(new IntPtr(-4));
        using(var probe=Start("Probe","--handle",true)){
            long hwnd=long.Parse(probe.StandardOutput.ReadLine());
            var log=probe.StandardOutput.ReadToEndAsync();
            using(var app=Start("native-bench",hwnd+" sensors editor",false)){
                for(int i=0; i<30 && (panel==IntPtr.Zero||hud==IntPtr.Zero); ++i){Thread.Sleep(100);Discover(app.Id);}
                Rectangle rect;
                Check(GetClientRect(panel,out rect)&&rect.Width>=500,"panel not found");
                scale=rect.Width/900.0;
                Thread.Sleep(2800);
                Click(324,30);
                Click(105,200);Click(160,660); // clear frame section
                Click(205,200);Thread.Sleep(2300);
                Click(160,660); // clear hardware selection
                Click(682,553); // two columns
                foreach(int row in new int[]{1,0,2,3,4}) Click(75,236+row*36);
                // Drag CPU usage to position 1 in the hardware-only preview.
                SendMessageW(panel,0x201,new IntPtr(1),PointAt(755,205));
                SendMessageW(panel,0x200,new IntPtr(1),PointAt(555,205));
                SendMessageW(panel,0x202,IntPtr.Zero,PointAt(555,205));
                Click(738,436);Click(657,436); // back and forward
                Click(255,200);
                foreach(int row in new int[]{0,1,4,5}) Click(75,236+row*36);
                Capture(panel,"sensors-ram");
                Click(155,200);
                foreach(int row in new int[]{0,1,2}) Click(75,236+row*36);
                Click(105,200);
                foreach(int row in new int[]{0,1,2}) Click(75,236+row*36);
                Click(205,200);
                Capture(panel,"sensors-cpu");
                Click(810,660);
                Thread.Sleep(2400);
                const string file=@"build\test-prefs.ini";
                const string selected="cpu.usage,cpu.clock,cpu.voltage,cpu.power,cpu.temp,ram.used,ram.usage,ram.dimm1,ram.dimm2,gpu.usage,gpu.temp,gpu.power";
                string prefs=File.ReadAllText(file);
                Console.WriteLine(prefs);
                Check(prefs.Contains("Order="+selected)&&prefs.Contains("Columns=2")&&prefs.Contains("Enabled=1")&&
                      prefs.Contains("Metrics=fps,low1,low01\r\n"),"order, selected metrics or columns");
                // Two columns with 5 CPU, 4 RAM and 3 GPU sensors need 3+2+2
                // rows, not six. The three FPS metrics set the 306-unit width.
                Rectangle grouped;
                Check(GetClientRect(hud,out grouped)&&grouped.Width>0&&grouped.Height>0&&
                      Math.Abs(grouped.Width*211-grouped.Height*306)<320,
                      "Two-column overlay should reserve seven hardware rows: "+grouped.Size);
                Capture(panel,"sensors-main");Capture(hud,"sensors-hud");
                Click(324,30);Click(205,200);Click(160,660);Click(685,660); // cancel must discard clear
                Check(File.ReadAllText(file)==prefs,"cancel");
                Click(132,489);Check(File.ReadAllText(file).Contains("Enabled=0"),"master off");
                Click(132,489);Check(File.ReadAllText(file)==prefs,"master restore");
                Console.WriteLine("Selection, drag, up/down, settings persistence, cancel and master switch passed.");
                Check(probe.WaitForExit(35000)&&app.WaitForExit(6000),"timed run failed");
                Console.WriteLine(File.ReadAllText(@"build\native-result.txt"));
                Console.WriteLine(log.GetAwaiter().GetResult());
                return app.ExitCode==0 && probe.ExitCode==0 ? 0 : 1;
            }
        }
    }
}
