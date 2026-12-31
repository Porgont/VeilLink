param([string]$SigningKey, [string]$Alias = 'veillink', [switch]$Release)
. "$PSScriptRoot/Deps.ps1"
$ErrorActionPreference='Stop'
if (!$env:ANDROID_HOME) { throw 'Set ANDROID_HOME to an SDK with platform 36 and build-tools 36.0.0.' }
if (!$env:JAVA_HOME) {throw 'Set JAVA_HOME to a JDK 17 or newer.' }
$bt="$env:ANDROID_HOME/build-tools/36.0.0"
$api="$env:ANDROID_HOME/platforms/android-36/android.jar"
$jdk="$env:JAVA_HOME/bin"
$jar="$deps/zxing.jar"
Get-VerifiedFile 'https://repo.maven.apache.org/maven2/com/google/zxing/core/3.5.4/core-3.5.4.jar' $jar '71DE5D89341B5FCF5DD89DA7F44E84D825D0E084CDF3EC77C9ABE26B0F0CEB13'
$dir=Join-Path $work 'android'
$src=Join-Path $repo 'android'
$bin=Join-Path $work 'bin'
foreach($d in @($dir,"$dir/gen","$dir/classes","$dir/dex","$dir/assets",$bin)) { New-Item -ItemType Directory -Force -Path $d | Out-Null }
# Use a new classes directory for each compilation to avoid stale class files.
$classes=Join-Path $dir ('classes/'+[Guid]::NewGuid().ToString('n'))
New-Item -ItemType Directory -Force -Path $classes | Out-Null
Copy-Item -LiteralPath "$repo/third_party/zxing-LICENSE.txt" -Destination "$dir/assets/zxing-LICENSE.txt"
Invoke-Checked "$bt/aapt2.exe" compile --dir "$src/res" -o "$dir/res.zip"
Invoke-Checked "$bt/aapt2.exe" link -I $api --manifest "$src/AndroidManifest.xml" --java "$dir/gen" -A "$dir/assets" -o "$dir/base.apk" "$dir/res.zip"
$files=(Get-ChildItem "$src/src","$dir/gen" -File -Recurse -Filter '*.java').FullName
Invoke-Checked "$jdk/javac.exe" '-J-Duser.language=en' -encoding UTF-8 '-g:none' -source 8 -target 8 '-Xlint:-options' -bootclasspath "$api;$bt/core-lambda-stubs.jar" -classpath $jar -d $classes @files
Invoke-Checked "$jdk/jar.exe" cf "$dir/veil.jar" -C $classes .
Invoke-Checked "$jdk/java.exe" -cp "$bt/lib/d8.jar" com.android.tools.r8.D8 --release --min-api 29 --lib $api --output "$dir/dex" "$dir/veil.jar" $jar
Invoke-Checked "$jdk/jar.exe" uf "$dir/base.apk" -C "$dir/dex" classes.dex
Invoke-Checked "$bt/zipalign.exe" -f 4 "$dir/base.apk" "$dir/aligned.apk"
if (!$SigningKey) {
    if ($Release) {throw 'Release builds require -SigningKey and VEILLINK_KEY_PASSWORD.'}
    $SigningKey="$work/dev.keystore"
    if (!(Test-Path -LiteralPath $SigningKey)) {
        Invoke-Checked "$jdk/keytool.exe" -genkeypair -keystore $SigningKey -alias $Alias -keyalg RSA -keysize 3072 -validity 7300 -storepass android -keypass android -dname 'CN=VeilLink development'
    }
    $pass='pass:android'
} else {
    if (!$env:VEILLINK_KEY_PASSWORD) {throw 'Set VEILLINK_KEY_PASSWORD only for the signing process.'}
    $pass='env:VEILLINK_KEY_PASSWORD'
}
Invoke-Checked "$jdk/java.exe" -jar "$bt/lib/apksigner.jar" sign --ks $SigningKey --ks-key-alias $Alias --ks-pass $pass --v4-signing-enabled false --out "$bin/VeilLink.apk" "$dir/aligned.apk"
Invoke-Checked "$jdk/java.exe" -jar "$bt/lib/apksigner.jar" verify --verbose "$bin/VeilLink.apk"
Write-Host "Built $bin/VeilLink.apk"

