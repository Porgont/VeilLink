using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;

namespace VeilLink {
    internal static class PaintKit {
        internal static Color C(int hex){return Color.FromArgb(unchecked((int)0xFF000000)|hex);}
        internal static readonly Color Ink=C(0x122539),Muted=C(0x526379),Dim=C(0x586C82),
            Base=C(0xF3F6F9),Panel=C(0xFFFFFF),Soft=C(0xEBF0F5),Line=C(0xE1E8EE),
            Mint=C(0x00795F),Deep=C(0xFFFFFF),Teal=C(0xDEF4EC),Red=C(0xB1283B),
            DarkRed=C(0xFFE4E8),Gold=C(0x915916);
        internal static GraphicsPath Round(RectangleF r,float radius){
            var path=new GraphicsPath();
            float d=Math.Max(1,Math.Min(radius*2,Math.Min(r.Width,r.Height)));
            path.AddArc(r.Left,r.Top,d,d,180,90);
            path.AddArc(r.Right-d,r.Top,d,d,270,90);
            path.AddArc(r.Right-d,r.Bottom-d,d,d,0,90);
            path.AddArc(r.Left,r.Bottom-d,d,d,90,90);
            path.CloseFigure();return path;
        }
        internal static void Fill(Graphics g, Color c,RectangleF r,float radius) {
            using(var p=Round(r,radius))using(var brush=new SolidBrush(c))g.FillPath(brush,p);
        }
        internal static Font Face(float size,bool strong=false,bool numeric=false){
            return new Font(numeric?"Segoe UI":"Microsoft YaHei UI",size,
                strong?FontStyle.Bold:FontStyle.Regular,GraphicsUnit.Pixel);
        }
        internal static void Text(Graphics g,string text,Font font,Color c,Rectangle r,bool right=false,bool center=false) {
            TextRenderer.DrawText(g,text,font,r,c,TextFormatFlags.VerticalCenter|TextFormatFlags.SingleLine|
                TextFormatFlags.NoPadding|TextFormatFlags.EndEllipsis|TextFormatFlags.NoPrefix|
                (right?TextFormatFlags.Right:center?TextFormatFlags.HorizontalCenter:TextFormatFlags.Left));
        }
    }
    internal class ActionButton : Button {
        [System.Runtime.InteropServices.DllImport("user32.dll",EntryPoint="SystemParametersInfoW")]
        static extern bool ReadAnimationPreference(uint action,uint param,out int value,uint flags);
        Color background,current,origin,destination;
        internal Color Label;
        Timer transition;
        long began;
        internal Color Background{
            get{return background;}
            set{if(background==value)return;background=value;Animate();}
        }
        static Color Mix(Color a,Color b,float t){
            return Color.FromArgb((int)(a.R+(b.R-a.R)*t),(int)(a.G+(b.G-a.G)*t),(int)(a.B+(b.B-a.B)*t));
        }
        void Animate(){
            var target=!Enabled?PaintKit.Soft:hover?Mix(Background,Background==PaintKit.Mint?PaintKit.Ink:PaintKit.Mint,.095f):Background;
            if(destination==target)return;
            destination=target;
            transition?.Stop();
            // A change of foreground contrast (for example, Start to Stop)
            // must never leave a pale label on a pale button during a fade.
            if(!IsHandleCreated || !Visible || current.IsEmpty || Math.Abs(target.GetBrightness()-current.GetBrightness())>.28f ||
                FindForm()?.Opacity==0 ||
                SystemInformation.HighContrast || !ReadAnimationPreference(0x1042,0,out int value,0) || value==0){
                current=target;Invalidate();return;
            }
            if(transition==null){
                transition=new Timer{Interval=16};
                transition.Tick+=(s,e)=>{
                    float t=Math.Min(1,(EnvironmentTick.Now-began)/145f);
                    current=Mix(origin,destination,1-(1-t)*(1-t)*(1-t));
                    if(t>=1 || !Visible){transition.Stop();current=destination;}
                    Invalidate();
                };
            }
            origin=current;began=EnvironmentTick.Now;
            transition.Start();Invalidate();
        }
        internal float Roundness=12;
        bool hover,held;
        internal ActionButton(string text,float scale,Color background,Color label,Action action){
            Text=text;Font=PaintKit.Face(14*scale,true);
            Background=background;Label=label;Roundness*=scale;
            FlatStyle=FlatStyle.Flat;FlatAppearance.BorderSize=0;
            UseVisualStyleBackColor=false;Cursor=Cursors.Hand;
            SetStyle(ControlStyles.UserPaint|ControlStyles.AllPaintingInWmPaint|ControlStyles.OptimizedDoubleBuffer,true);
            Click+=(s,e)=>action();
        }
        protected override void OnMouseEnter(EventArgs e){base.OnMouseEnter(e);hover=true;Animate();}
        protected override void OnMouseLeave(EventArgs e){base.OnMouseLeave(e);hover=held=false;Animate();Invalidate();}
        protected override void OnMouseDown(MouseEventArgs e){base.OnMouseDown(e);held=true;Invalidate();}
        protected override void OnMouseUp(MouseEventArgs e){base.OnMouseUp(e);held=false;Invalidate();}
        protected override void OnEnabledChanged(EventArgs e){base.OnEnabledChanged(e);Animate();}
        protected override void Dispose(bool disposing){
            if(disposing)transition?.Dispose();
            base.Dispose(disposing);
        }
        protected virtual void DrawContent(Graphics g,Color ink){
            PaintKit.Text(g,Text,Font,ink,ClientRectangle,false,true);
        }
        protected override void OnPaint(PaintEventArgs e){
            var g=e.Graphics;g.SmoothingMode=SmoothingMode.AntiAlias;
            g.Clear(BackColor);
            var c=held?Mix(current,PaintKit.Ink,.10f):current;
            float inset=held && Enabled?Math.Max(.65f,Height*.018f):0;
            PaintKit.Fill(g,c,new RectangleF(inset,inset,Width-1-inset*2,Height-1-inset*2),Roundness);
            DrawContent(g,Enabled?Label:PaintKit.Dim);
            if(Focused && ShowFocusCues)ControlPaint.DrawFocusRectangle(g,new Rectangle(5,5,Width-10,Height-10));
        }
    }
    internal abstract class ScreenForm : Form {
        protected readonly float sc;
        internal int Px(float n){return (int)Math.Round(n*sc);}
        protected Rectangle R(float x,float y,float w,float h){return new Rectangle(Px(x),Px(y),Px(w),Px(h));}
        protected ScreenForm(string title,int w,int h) {
            Text=title;BackColor=PaintKit.Base;ForeColor=PaintKit.Ink;DoubleBuffered=true;
            AutoScaleMode=AutoScaleMode.None;
            Icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath);
            FormBorderStyle=FormBorderStyle.FixedSingle;MaximizeBox=false;
            StartPosition=FormStartPosition.CenterScreen;
            var area=Screen.PrimaryScreen.WorkingArea;
            using(var g=CreateGraphics())
                sc=Math.Min(g.DpiX/96f,Math.Min((area.Height-74f)/h,(area.Width-20f)/w));
            sc=Math.Max(.6f,sc);
            ClientSize=new Size(Px(w),Px(h));
            Font=PaintKit.Face(14*sc);
            int dark=0;
            try{Platform.DwmSetWindowAttribute(Handle,20,ref dark,4);}catch{}
        }
        protected ActionButton ButtonAt(string text,int x,int y,int w,int h,Color bg,Color ink,Action action,bool card=false) {
            var v=new ActionButton(text,sc,bg,ink,action){Bounds=R(x,y,w,h),BackColor=card?PaintKit.Panel:PaintKit.Base};
            Controls.Add(v);return v;
        }
        protected void Box(Graphics g,Color c,float x,float y,float w,float h,float radius=17){
            PaintKit.Fill(g,c,R(x,y,w,h),radius*sc);
        }
        protected void T(Graphics g,string text,float x,float y,float w,float h,int size,Color c,
                         bool bold=false,bool right=false,bool center=false,bool number=false) {
            using(var f=PaintKit.Face(size*sc,bold,number))
                PaintKit.Text(g,text,f,c,R(x,y,w,h),right,center);
        }
        protected void Rule(Graphics g,int y,int w=424,int x=40){using(var p=new Pen(PaintKit.Line))g.DrawLine(p,Px(x),Px(y),Px(x+w),Px(y));}
        protected ComboBox Choice(int x,int y,int width){
            var b=new ComboBox{Bounds=R(x,y,width,34),DropDownStyle=ComboBoxStyle.DropDownList,
                BackColor=PaintKit.Soft,ForeColor=PaintKit.Ink,FlatStyle=FlatStyle.Flat,
                DrawMode=DrawMode.OwnerDrawFixed,ItemHeight=Px(28),Font=PaintKit.Face(14*sc)};
            b.DrawItem+=(s,e)=>{
                if(e.Index<0)return;
                var color=(e.State&DrawItemState.Selected)!=0?PaintKit.Teal:PaintKit.Soft;
                using(var brush=new SolidBrush(color))e.Graphics.FillRectangle(brush,e.Bounds);
                Rectangle r=e.Bounds;r.Inflate(-Px(7),0);
                PaintKit.Text(e.Graphics,b.Items[e.Index].ToString(),b.Font,PaintKit.Ink,r);
            };
            Controls.Add(b);return b;
        }
        protected NumericUpDown Numeric(int x,int y,int w,int min,int max,int value){
            var n=new NumericUpDown{Bounds=R(x,y,w,35),BackColor=PaintKit.Soft,ForeColor=PaintKit.Ink,
                Font=PaintKit.Face(17*sc,false,true),BorderStyle=BorderStyle.FixedSingle,Minimum=min,Maximum=max,Value=value};
            Controls.Add(n);return n;
        }
        protected void Explain(string text){MessageBox.Show(this,text,"VeilLink",MessageBoxButtons.OK,MessageBoxIcon.Information);}
        protected bool Confirm(string question) {
            return MessageBox.Show(this,question,"VeilLink",MessageBoxButtons.YesNo,MessageBoxIcon.Question,
                MessageBoxDefaultButton.Button2)==DialogResult.Yes;
        }
    }
}
