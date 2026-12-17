param([Parameter(Mandatory)][string]$Stage)
Add-Type -AssemblyName System.Drawing
# WiX InstallDir uses a 164 px left rail and reserves the rest for localized text.
foreach($kind in 'Welcome','Header'){
    $h=if($kind -eq 'Welcome'){312}else{58}
    $bmp=[Drawing.Bitmap]::new(493,$h,[Drawing.Imaging.PixelFormat]::Format24bppRgb)
    $g=[Drawing.Graphics]::FromImage($bmp)
    $g.Clear([Drawing.Color]::White)
    $g.SmoothingMode='AntiAlias'
    $g.TextRenderingHint='AntiAliasGridFit'
    $ink=[Drawing.Color]::FromArgb(17,32,32)
    $accent=[Drawing.Color]::FromArgb(174,223,168)
    $mint=[Drawing.SolidBrush]::new($accent)
    $icon=[Drawing.Icon]::new("$PWD\branding\gamma-ray.ico",64,64)
    if($kind -eq 'Welcome'){
        $fill=[Drawing.Drawing2D.LinearGradientBrush]::new([Drawing.Rectangle]::new(0,0,164,$h),$ink,[Drawing.Color]::FromArgb(40,73,64),90.0)
        $g.FillRectangle($fill,0,0,164,$h)
        $fill.Dispose()
        $pen=[Drawing.Pen]::new([Drawing.Color]::FromArgb(65,116,169,145),1)
        for($i=0;$i -lt 26;$i++){
            $path=for($x=-10;$x -lt 175;$x+=3){
                $y=182+$i*5+15*[Math]::Sin($x/31+$i*.135)+6*[Math]::Cos($x/17-$i*.08)
                [Drawing.PointF]::new($x,$y)
            }
            $g.SetClip([Drawing.Rectangle]::new(0,0,164,$h))
            $g.DrawLines($pen,[Drawing.PointF[]]$path)
        }
        $pen.Dispose()
        $g.DrawIcon($icon,[Drawing.Rectangle]::new(15,25,55,55))
        $small=[Drawing.Font]::new('Segoe UI',13,[Drawing.FontStyle]::Bold,[Drawing.GraphicsUnit]::Pixel)
        $title=[Drawing.Font]::new('Segoe UI',26,[Drawing.FontStyle]::Bold,[Drawing.GraphicsUnit]::Pixel)
        $g.DrawString('GAMMA-RAY',$small,$mint,17,98)
        $g.DrawString('СПУСК',$title,[Drawing.Brushes]::White,15,114)
        $small.Dispose();$title.Dispose()
    }else{
        $g.DrawIcon($icon,[Drawing.Rectangle]::new(437,8,42,42))
        $g.FillRectangle($mint,0,55,493,3)
    }
    $g.Dispose();$mint.Dispose();$icon.Dispose()
    $bmp.Save("$Stage/$kind.bmp",[Drawing.Imaging.ImageFormat]::Bmp)
    $bmp.Dispose()
}
