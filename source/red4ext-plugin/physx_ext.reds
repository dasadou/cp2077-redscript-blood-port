// Native PhysX extender API exported by CP2077_Blood_PhysX.dll.
// Registration happens in C++ PostRegisterPhysXTypes.

public static native func PhysXExtIsReady() -> Bool
public static native func PhysXExtCreateSphere(pos: Vector4, radius: Float, dynamic: Bool) -> Uint64
public static native func PhysXExtCreateBox(pos: Vector4, halfExtents: Vector4, dynamic: Bool) -> Uint64
public static native func PhysXExtDestroyBody(handle: Uint64) -> Void
public static native func PhysXExtSetPose(handle: Uint64, pos: Vector4, rot: Quaternion) -> Void
public static native func PhysXExtSetVelocity(handle: Uint64, velocity: Vector4) -> Void
public static native func PhysXExtApplyImpulse(handle: Uint64, impulse: Vector4) -> Void
public static native func PhysXExtSetMass(handle: Uint64, mass: Float) -> Void
public static native func PhysXExtSetCCD(handle: Uint64, enable: Bool) -> Void
