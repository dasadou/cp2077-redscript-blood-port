// Native functions exported by CP2077_Blood_PhysX.dll. The declarations must be
// visible to the redscript compiler; registration happens in C++ PostRegisterTypes.
//
// Hit data is read in redscript and passed explicitly. Reading gameHitEvent
// fields through native RTTI is fragile in this build, so the script boundary
// carries plain values instead.

public static native func BloodOnHit(entity: ref<GameObject>, position: Vector4, direction: Vector4, attackType: Int32, spread: Int32) -> Void
public static native func BloodOnDeath(entity: ref<GameObject>) -> Void

@wrapMethod(NPCPuppet)
public cb func OnHit(evt: ref<gameHitEvent>) -> Bool {
    let position = evt.hitPosition;
    let direction = evt.hitDirection;
    let attackType: Int32 = 0;
    let spread: Int32 = 0;

    let attackData = evt.attackData;
    if IsDefined(attackData) {
        attackType = EnumInt(attackData.attackType);
        spread = attackData.numAttackSpread;
    }

    BloodOnHit(this, position, direction, attackType, spread);
    return wrappedMethod(evt);
}

@wrapMethod(NPCPuppet)
public cb func OnDeath(evt: ref<gameDeathEvent>) -> Bool {
    BloodOnDeath(this);
    return wrappedMethod(evt);
}
