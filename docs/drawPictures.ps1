# Draws the README's pictures from the body itself: every still comes from galena.exe --render, and the question
# window from a hidden body on a pipe of its own. Build the body first.
param(
  [string]$galena = (Join-Path (Split-Path $PSScriptRoot -Parent) 'body\build\Release\galena.exe')
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName System.Core

Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

public static class PictureHelper {
  public static Rectangle alphaBounds(Bitmap picture) {
    BitmapData data = picture.LockBits(new Rectangle(0, 0, picture.Width, picture.Height), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
    try {
      byte[] bytes = new byte[data.Stride * picture.Height];
      Marshal.Copy(data.Scan0, bytes, 0, bytes.Length);
      int left = picture.Width, top = picture.Height, right = -1, bottom = -1;
      for (int y = 0; y < picture.Height; y++) {
        for (int x = 0; x < picture.Width; x++) {
          if (bytes[y * data.Stride + x * 4 + 3] > 8) {
            if (x < left) left = x;
            if (x > right) right = x;
            if (y < top) top = y;
            if (y > bottom) bottom = y;
          }
        }
      }
      if (right < 0) return Rectangle.Empty;
      return Rectangle.FromLTRB(left, top, right + 1, bottom + 1);
    } finally {
      picture.UnlockBits(data);
    }
  }

  [DllImport("user32.dll")] static extern bool EnumWindows(EnumWindowsProc callback, IntPtr parameter);
  delegate bool EnumWindowsProc(IntPtr window, IntPtr parameter);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint processID);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr window, System.Text.StringBuilder name, int length);
  [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr window, IntPtr after, int x, int y, int width, int height, uint flags);
  [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr window, out Box box);
  [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr window, IntPtr context, uint flags);
  [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr window, int attribute, out Box box, int size);
  [StructLayout(LayoutKind.Sequential)] struct Box { public int Left, Top, Right, Bottom; }

  public static IntPtr findWindow(uint processID, string className) {
    IntPtr found = IntPtr.Zero;
    EnumWindows((window, parameter) => {
      uint owner;
      GetWindowThreadProcessId(window, out owner);
      System.Text.StringBuilder name = new System.Text.StringBuilder(64);
      GetClassName(window, name, name.Capacity);
      if (owner == processID && name.ToString() == className) {
        found = window;
        return false;
      }
      return true;
    }, IntPtr.Zero);
    return found;
  }

  // A hidden window prints black, so it is shown far off every screen first.
  public static void showOffScreen(IntPtr window) {
    SetWindowPos(window, IntPtr.Zero, -6000, -6000, 0, 0, 0x0001 | 0x0004 | 0x0010 | 0x0040);
  }

  // The window's rectangle takes in its invisible resize borders, which print black; the frame DWM draws is what shows.
  public static Bitmap capture(IntPtr window) {
    Box box;
    GetWindowRect(window, out box);
    Box frame;
    if (DwmGetWindowAttribute(window, 9, out frame, Marshal.SizeOf(typeof(Box))) != 0) throw new InvalidOperationException("DwmGetWindowAttribute failed");
    using (Bitmap whole = new Bitmap(box.Right - box.Left, box.Bottom - box.Top, PixelFormat.Format32bppArgb)) {
      using (Graphics canvas = Graphics.FromImage(whole)) {
        IntPtr context = canvas.GetHdc();
        try {
          if (!PrintWindow(window, context, 2)) throw new InvalidOperationException("PrintWindow failed");
        } finally {
          canvas.ReleaseHdc(context);
        }
      }
      Rectangle shown = Rectangle.FromLTRB(frame.Left - box.Left, frame.Top - box.Top, frame.Right - box.Left, frame.Bottom - box.Top);
      return whole.Clone(shown, PixelFormat.Format32bppArgb);
    }
  }
}
'@

$documents = $PSScriptRoot
$scratch = Join-Path ([IO.Path]::GetTempPath()) ('galenaPictures' + [Guid]::NewGuid().ToString('N'))
$backgroundColor = [Drawing.Color]::FromArgb(58, 74, 99)
$labelColor = [Drawing.Color]::FromArgb(226, 230, 236)
$padding = 18
$readmeWidth = 880
$renderCount = 0

if (-not (Test-Path $galena)) {
  throw "build the body first: $galena is missing"
}

# Windows PowerShell joins an argument list with spaces and no quoting, so a path with a space would come apart.
function Join-Arguments([string[]]$arguments) {
  return ($arguments | ForEach-Object { if ($_ -match '[\s"]') { '"' + $_ + '"' } else { $_ } }) -join ' '
}

function Invoke-Render([string[]]$arguments, [double]$scale) {
  $script:renderCount++
  $path = Join-Path $scratch ("still$($script:renderCount).png")
  $all = @('--render', $path, '--scale', $scale.ToString([Globalization.CultureInfo]::InvariantCulture), '--settings', (Join-Path $scratch 'noSettings.txt')) + $arguments
  $errorPath = Join-Path $scratch 'renderError.txt'
  $process = Start-Process -FilePath $galena -ArgumentList (Join-Arguments $all) -NoNewWindow -Wait -PassThru -RedirectStandardError $errorPath
  if ($process.ExitCode -ne 0) {
    throw "galena.exe $(Join-Arguments $all) failed: $(Get-Content $errorPath -Raw)"
  }
  return New-Object Drawing.Bitmap($path)
}

function Get-Crop($pictures, $region, [double]$scale) {
  if ($null -ne $region) {
    return New-Object Drawing.Rectangle([int]($region[0] * $scale), [int]($region[1] * $scale), [int](($region[2] - $region[0]) * $scale), [int](($region[3] - $region[1]) * $scale))
  }
  $union = [Drawing.Rectangle]::Empty
  foreach ($picture in $pictures) {
    $bounds = [PictureHelper]::alphaBounds($picture)
    if ($bounds.IsEmpty) { continue }
    if ($union.IsEmpty) { $union = $bounds } else { $union = [Drawing.Rectangle]::Union($union, $bounds) }
  }
  if ($union.IsEmpty) {
    throw 'the stills drew nothing to crop to'
  }
  return $union
}

# The labels are sized for the width GitHub shows a README at, so every sheet's words read the same size there.
function Save-Sheet([string]$name, $cells, [int]$columns) {
  $cellWidth = ($cells | ForEach-Object { $_.Picture.Width } | Measure-Object -Maximum).Maximum + 2 * $padding
  $sheetWidth = [int]($cellWidth * $columns)
  $labelPixels = [Math]::Max(16, [Math]::Round(15 * $sheetWidth / $readmeWidth))
  $labelHeight = [int]($labelPixels * 2)
  $cellHeight = ($cells | ForEach-Object { $_.Picture.Height } | Measure-Object -Maximum).Maximum + $padding + $labelHeight
  $rows = [Math]::Ceiling($cells.Count / $columns)
  $sheet = New-Object Drawing.Bitmap($sheetWidth, [int]($cellHeight * $rows + $padding))
  $canvas = [Drawing.Graphics]::FromImage($sheet)
  $font = New-Object Drawing.Font('Segoe UI', [single]$labelPixels, [Drawing.FontStyle]::Regular, [Drawing.GraphicsUnit]::Pixel)
  $brush = New-Object Drawing.SolidBrush($labelColor)
  $centered = New-Object Drawing.StringFormat
  try {
    $canvas.Clear($backgroundColor)
    $canvas.TextRenderingHint = [Drawing.Text.TextRenderingHint]::AntiAliasGridFit
    $centered.Alignment = [Drawing.StringAlignment]::Center
    $pictureHeight = $cellHeight - $padding - $labelHeight
    for ($index = 0; $index -lt $cells.Count; $index++) {
      $cell = $cells[$index]
      $left = ($index % $columns) * $cellWidth
      $top = [Math]::Floor($index / $columns) * $cellHeight + $padding
      $x = $left + [int](($cellWidth - $cell.Picture.Width) / 2)
      $y = $top + [int](($pictureHeight - $cell.Picture.Height) / 2)
      $canvas.DrawImage($cell.Picture, $x, $y, $cell.Picture.Width, $cell.Picture.Height)
      $labelBox = New-Object Drawing.RectangleF($left, ($top + $pictureHeight + $labelPixels / 3), $cellWidth, $labelHeight)
      $canvas.DrawString($cell.Label, $font, $brush, $labelBox, $centered)
    }
    $path = Join-Path $documents "$name.png"
    $sheet.Save($path, [Drawing.Imaging.ImageFormat]::Png)
    Write-Host "wrote $path"
  } finally {
    $centered.Dispose()
    $brush.Dispose()
    $font.Dispose()
    $canvas.Dispose()
    $sheet.Dispose()
  }
}

# Renders every still of a sheet, crops them all to one region (or to what they draw between them), and saves it.
function Save-RenderedSheet([string]$name, $stills, [int]$columns, [double]$scale, $region) {
  $pictures = @()
  $cells = @()
  try {
    foreach ($still in $stills) {
      $pictures += Invoke-Render $still.Arguments $scale
    }
    $crop = Get-Crop $pictures $region $scale
    for ($index = 0; $index -lt $stills.Count; $index++) {
      $cells += @{ Label = $stills[$index].Label; Picture = $pictures[$index].Clone($crop, [Drawing.Imaging.PixelFormat]::Format32bppArgb) }
    }
    Save-Sheet $name $cells $columns
  } finally {
    $pictures | ForEach-Object { $_.Dispose() }
    $cells | ForEach-Object { $_.Picture.Dispose() }
  }
}

function New-Still([string]$label, [string[]]$arguments) {
  return @{ Label = $label; Arguments = $arguments }
}

function Send-BodyCommand([string]$pipe, [string]$line) {
  $connection = New-Object IO.Pipes.NamedPipeClientStream('.', $pipe, [IO.Pipes.PipeDirection]::InOut)
  try {
    $connection.Connect(5000)
    $bytes = [Text.Encoding]::UTF8.GetBytes($line + "`n")
    $connection.Write($bytes, 0, $bytes.Length)
    $reader = New-Object IO.StreamReader($connection, [Text.Encoding]::UTF8)
    $reading = $reader.ReadLineAsync()
    if (-not $reading.Wait(10000)) {
      throw "the body did not answer $line"
    }
    $answer = $reading.Result
  } finally {
    $connection.Dispose()
  }
  if ($answer -notmatch '^ok( |$)') {
    throw "the body answered '$answer' to $line"
  }
  return $answer -replace '^ok ?', ''
}

function ConvertTo-Encoded([string]$words) {
  return [Uri]::EscapeDataString($words)
}

function ConvertTo-Field([string[]]$parts, [bool]$required, [string[]]$options) {
  $encoded = @($parts | ForEach-Object { ConvertTo-Encoded $_ }) + @($(if ($required) { '1' } else { '0' })) + @($options | ForEach-Object { ConvertTo-Encoded $_ })
  return 'field=' + ($encoded -join ',')
}

# Asks a hidden body of its own for its moods and draws the question window it opens.
function Get-BodyPictures {
  $pipe = 'galenaPictures' + [Guid]::NewGuid().ToString('N')
  $bodyArguments = @('--pipe', $pipe, '--hidden', '--silent', '--place', (Join-Path $scratch 'place.txt'), '--settings', (Join-Path $scratch 'noSettings.txt'))
  $body = Start-Process -FilePath $galena -ArgumentList (Join-Arguments $bodyArguments) -PassThru
  try {
    $deadline = (Get-Date).AddSeconds(10)
    while ($true) {
      try {
        $vocabulary = Send-BodyCommand $pipe 'vocabulary'
        break
      } catch {
        if ($body.HasExited -or (Get-Date) -gt $deadline) { throw }
        Start-Sleep -Milliseconds 200
      }
    }
    $moods = @((($vocabulary -split ' ' | Where-Object { $_ -like 'moods=*' }) -replace '^moods=', '') -split ',')

    $ask = 'ask title=' + (ConvertTo-Encoded 'A token for the build server') +
      ' detail=' + (ConvertTo-Encoded 'It goes to OpenBao and never comes back to the session.') +
      ' ' + (ConvertTo-Field @('secret', 'token', 'Token', '') $true @()) +
      ' ' + (ConvertTo-Field @('pick', 'lasts', 'Expires in', '90 days') $true @('30 days', '90 days', 'A year')) +
      ' choice=' + (ConvertTo-Encoded 'Save it') +
      ' store=' + (ConvertTo-Encoded 'https://openbao.example') + ' login=example path=example'
    Send-BodyCommand $pipe $ask | Out-Null
    Send-BodyCommand $pipe 'open' | Out-Null
    $window = [IntPtr]::Zero
    $deadline = (Get-Date).AddSeconds(5)
    while ($window -eq [IntPtr]::Zero) {
      if ((Get-Date) -gt $deadline) { throw 'the question window did not appear' }
      Start-Sleep -Milliseconds 100
      $window = [PictureHelper]::findWindow([uint32]$body.Id, 'galenaQuestion')
    }
    [PictureHelper]::showOffScreen($window)
    Start-Sleep -Milliseconds 600
    $questionWindow = [PictureHelper]::capture($window)
    Send-BodyCommand $pipe 'withdraw' | Out-Null
    return @{ Moods = $moods; QuestionWindow = $questionWindow }
  } finally {
    if (-not $body.HasExited) {
      try {
        Send-BodyCommand $pipe 'quit' | Out-Null
      } finally {
        if (-not $body.WaitForExit(20000)) {
          $body.Kill()
          throw 'the picture body did not quit and was ended'
        }
      }
    }
  }
}

New-Item -ItemType Directory -Path $scratch | Out-Null
$fromBody = $null
try {
  $fromBody = Get-BodyPictures

  $moodStills = @($fromBody.Moods | ForEach-Object { New-Still $_ @('--mood', $_) }) + @(New-Still 'speaking' @('--level', '0.6', '--seconds', '0.3'))
  Save-RenderedSheet 'moods' $moodStills 5 0.6 $null

  Save-RenderedSheet 'session' @(
    (New-Still 'green: the session is there' @('--link', 'ready')),
    (New-Still 'amber: starting' @('--asleep', '--link', 'starting')),
    (New-Still 'red: signed out' @('--asleep', '--link', 'login', '--button')),
    (New-Still 'grey: no session, dormant' @('--asleep', '--link', 'down'))
  ) 4 0.6 $null

  $letter = Invoke-Render @('--question') 0.62
  try {
    $letterCell = @{ Label = 'a question waiting in the slot'; Picture = $letter.Clone((Get-Crop @($letter) $null 0.62), [Drawing.Imaging.PixelFormat]::Format32bppArgb) }
    try {
      Save-Sheet 'question' @($letterCell, @{ Label = 'the window a click opens'; Picture = $fromBody.QuestionWindow }) 2
    } finally {
      $letterCell.Picture.Dispose()
    }
  } finally {
    $letter.Dispose()
  }

  Save-RenderedSheet 'knob' @(
    (New-Still 'volume 0' @('--volume', '0')),
    (New-Still 'volume 100' @('--volume', '100')),
    (New-Still 'volume 200' @('--volume', '200')),
    (New-Still 'turning' @('--volume', '140', '--turning'))
  ) 4 2.5 @(323, 206, 420, 296)

  Save-RenderedSheet 'usage' @(
    (New-Still 'below 75%: dark at rest' @('--usageWeek', '40', '--usageFable', '20')),
    (New-Still 'pointed at' @('--usageWeek', '40', '--usageFable', '20', '--hover')),
    (New-Still 'Week amber' @('--usageWeek', '80', '--usageFable', '20', '--seconds', '0.5')),
    (New-Still 'Week amber, Fable red' @('--usageWeek', '80', '--usageFable', '95', '--seconds', '0.5')),
    (New-Still 'pinned' @('--usageWeek', '40', '--usageFable', '20', '--pinned')),
    (New-Still 'not known, pointed at' @('--hover'))
  ) 3 2.0 @(323, 131, 462, 296)

  Save-RenderedSheet 'cat' @(
    (New-Still 'fresh session' @('--petSession', '0', '--petWeek', '20')),
    (New-Still 'half the session' @('--petSession', '50', '--petWeek', '80', '--seconds', '0.5')),
    (New-Still 'spent: asleep' @('--petSession', '100', '--petWeek', '95', '--seconds', '0.5')),
    (New-Still 'pointed at' @('--petSession', '30', '--petWeek', '40', '--petHover'))
  ) 4 1.4 @(283, 340, 470, 490)

  Save-RenderedSheet 'zoomies' @(
    (New-Still 'a new session: zoomies' @('--petSession', '0', '--petWeek', '20', '--zoomies', '1.2')),
    (New-Still 'and back' @('--petSession', '0', '--petWeek', '20', '--zoomies', '2.8'))
  ) 2 0.8 $null

  Save-RenderedSheet 'bird' @(
    (New-Still 'a full month' @('--petVoice', '0')),
    (New-Still 'half used' @('--petVoice', '50')),
    (New-Still 'running low' @('--petVoice', '92', '--seconds', '0.4')),
    (New-Still 'out: landed, tape slack' @('--petVoice', '100')),
    (New-Still 'Galena speaking' @('--petVoice', '50', '--level', '0.6', '--seconds', '0.3')),
    (New-Still 'a new month: rewinding' @('--petVoice', '0', '--rewind', '0.5')),
    (New-Still 'pointed at' @('--petVoice', '50', '--petHover'))
  ) 4 1.6 @(92, 15, 268, 122)

  # 1797706800 is 2026-12-19 and 1784487600 is 2026-07-19; the resets and the boost are placed around them.
  $everyone = @('--petSession', '30', '--petWeek', '40', '--petVoice', '50')
  Save-RenderedSheet 'presents' @(
    (New-Still 'free resets, and usage going 2x' ($everyone + @('--now', '1797706800', '--claudeBoost', '2@1799020800', '--claudeResets', '1797969600', '--codexResets', '1797969600', '--voiceResets', '1797969600'))),
    (New-Still 'pointed at' ($everyone + @('--now', '1797706800', '--claudeBoost', '2@1799020800', '--claudeResets', '1797969600', '--offerHover'))),
    (New-Still 'two, one on its last day' ($everyone + @('--now', '1797706800', '--claudeBoost', '2@1799020800', '--claudeResets', '1797735600,1797969600', '--codexResets', '1797735600'))),
    (New-Still 'used' ($everyone + @('--now', '1797706800', '--claudeResets', 'none', '--opening', '0.6'))),
    (New-Still 'out of season' ($everyone + @('--now', '1784487600', '--claudeBoost', '2@1785000000', '--offerHover')))
  ) 3 0.8 $null
} finally {
  if ($null -ne $fromBody) {
    $fromBody.QuestionWindow.Dispose()
  }
  Remove-Item -Recurse -Force $scratch
}
