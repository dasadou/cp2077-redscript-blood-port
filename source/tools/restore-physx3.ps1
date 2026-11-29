# Restores the original PhysX 3.4 DLLs after the PhysX 5 swap experiment.
$backup = 'C:\Users\Poopie\Documents\CP2077_Physx\backups\physx3-original'
$game = 'C:\Games\Cyberpunk_2077\bin\x64'

if (-not (Test-Path $backup)) { throw "Backup missing: $backup" }
foreach ($name in 'PhysX3_x64.dll','PhysX3Common_x64.dll','PhysX3Cooking_x64.dll','PxFoundation_x64.dll','PhysX3CharacterKinematic_x64.dll') {
    Copy-Item -Force "$backup\$name" "$game\$name"
    Write-Host "Restored $name"
}
