using System;
using System.IO;
using System.Text;
using System.Linq;
using System.Globalization;
using System.Collections.Generic;
using System.Windows.Forms;
using System.Drawing;

sealed class AirProfile : StudioWindow {
    static readonly CultureInfo Inv=CultureInfo.InvariantCulture;
    static void Require(bool condition,int line){
        if(!condition)throw new InvalidDataException("Проверьте строку "+line+" файла gamma.air.");
    }
    internal static string Validate(string text){
        var names=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var boxes=new List<float[]>();
        int doors=0,line=0;
        var result=new StringBuilder();
        using(var reader=new StringReader(text)){
            string s;
            while((s=reader.ReadLine())!=null){
                ++line;
                int hash=s.IndexOf('#');
                string[] fields=(hash<0?s:s.Substring(0,hash)).Split((char[])null,StringSplitOptions.RemoveEmptyEntries);
                if(fields.Length==0){result.AppendLine(s);continue;}
                var tag=fields[0];
                Require(tag=="surface"||tag=="room"||tag=="door",line);
                Require(fields.Length==(tag=="surface"?4:tag=="room"?8:12),line);
                float[] v=new float[fields.Length];
                for(int i=tag=="surface"?3:1;i<fields.Length;i++){
                    float n;
                    Require(Single.TryParse(fields[i].Replace(',','.'),NumberStyles.Float,Inv,out n)&&
                        n>=-10000&&n<=10000,line);
                    if((tag=="door"&&i<=3)||(tag=="room"&&i==7))Require(n>=0&&n==(int)n,line);
                    fields[i]=n.ToString("R",Inv);v[i]=n;
                }
                if(tag=="surface"){
                    var name=fields[1];
                    Require(name.Length<=127&&name.All(c=>c>=33&&c<127)&&names.Add(name.Replace('\\','/'))&&
                        names.Count<=256&&(fields[2]=="sand"||fields[2]=="dust")&&v[3]>=0&&v[3]<=4,line);
                }else if(tag=="room"){
                    Require(boxes.Count<8&&v[7]<=1&&v[1]<v[4]&&v[2]<v[5]&&v[3]<v[6],line);
                    foreach(var b in boxes)Require(Enumerable.Range(1,3).Any(i=>v[i]>=b[i+3]||v[i+3]<=b[i]),line);
                    boxes.Add(v);
                }else{
                    Require(++doors<=12&&v[1]<boxes.Count&&v[2]<boxes.Count&&v[1]!=v[2]&&v[3]<3&&
                        v[10]>=0&&v[10]<=1&&Math.Abs(v[11])<=20,line);
                    var a=boxes[(int)v[1]];var b=boxes[(int)v[2]];
                    for(int k=0;k<3;k++){
                        float start=v[4+k],end=v[7+k];
                        Require(k==v[3]?start==end&&start==a[4+k]&&end==b[1+k]:
                            start<end&&start>=Math.Max(a[1+k],b[1+k])&&end<=Math.Min(a[4+k],b[4+k]),line);
                    }
                }
                result.Append(String.Join(" ",fields));
                if(hash>=0)result.Append(" "+s.Substring(hash));
                result.AppendLine();
            }
        }
        if(Encoding.UTF8.GetByteCount(result.ToString())>65536)
            throw new InvalidDataException("Профиль воздуха превышает 64 КиБ.");
        return result.ToString();
    }
    static byte[] Read(string path){
        if(!File.Exists(path))return new byte[0];
        if(new FileInfo(path).Length>65536)throw new InvalidDataException("Профиль воздуха превышает 64 КиБ.");
        return File.ReadAllBytes(path);
    }
    internal AirProfile(string folder){
        string path=Path.Combine(folder,"gamma.air");
        var original=Read(path);
        var encoding=new UTF8Encoding(false,true);
        Studio.Setup(this,"Локальный воздух R4",850,578);
        Studio.Text(this,"Пыль, песок и дым",26,13,780,44,19,Studio.Paper,true);
        Studio.Text(this,"Материал из GameMtlLib, тип dust или sand, сила от 0 до 4. Ноль отключает эффект.",26,61,795,30,10,Studio.Mint);
        Studio.Text(this,"Комнаты нумеруются с 0. Для проёма укажите ось общей стены 0, 1 или 2 по X, Y или Z.",26,92,795,27,10,Studio.Faint);
        var box=new TextBox{Multiline=true,AcceptsReturn=true,WordWrap=false,ScrollBars=ScrollBars.Both,
            BackColor=Studio.Panel,ForeColor=Studio.Paper,BorderStyle=BorderStyle.FixedSingle,
            Font=new Font("Consolas",11),MaxLength=65536};
        box.SetBounds(26,125,798,284);
        box.Text=original.Length>0?encoding.GetString(original).TrimStart('\ufeff'):
            "# surface имя тип сила\r\n# room x0 y0 z0 x1 y1 z1 крыша(0/1)\r\n"+
            "# door откуда куда ось x0 y0 z0 x1 y1 z1 открытие(0..1) поток(-20..20)\r\n";
        Controls.Add(box);
        Studio.Text(this,"Для R4 положите gamma.air в папку уровня и включите -gamma_scatter. Для Horizon сохраните рядом с моделью как имя.grm.air.",26,416,798,48,10,Studio.Faint);
        Studio.Action(this,"Материал",26,484,135,()=>box.AppendText("\r\nsurface ground/sand sand 1\r\n"));
        Studio.Action(this,"Проверить",171,484,129,()=>{
            Validate(box.Text);MessageBox.Show(this,"Формат профиля корректен.","Gamma-Ray");
        });
        CancelButton=Studio.Action(this,"Закрыть",508,484,121,Close);
        Studio.Action(this,"Сохранить",638,484,186,()=>{
            string value=Validate(box.Text);
            if(!Read(path).SequenceEqual(original))throw new IOException("Профиль изменился на диске.");
            string temp=path+"."+Guid.NewGuid().ToString("N")+".tmp";
            try{
                File.WriteAllText(temp,value,encoding);
                if(File.Exists(path))File.Replace(temp,path,null);else File.Move(temp,path);
            }finally{if(File.Exists(temp))File.Delete(temp);}
            box.Modified=false;Close();
        },true);
        FormClosing+=(s,e)=>{
            if(box.Modified&&MessageBox.Show(this,"Закрыть без сохранения?","Gamma-Ray",
                MessageBoxButtons.YesNo,MessageBoxIcon.Question)!=DialogResult.Yes)e.Cancel=true;
        };
    }
}
