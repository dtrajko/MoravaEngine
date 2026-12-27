using System.Numerics;

namespace Morava
{
    /// <summary>
    /// A body gone limp (Shooter Phase 12): a skinned model's bones thrown about by physics instead of its animator. The
    /// ragdoll is made of the model's hitboxes (its children with a Bone Attachment, a Collider and a Rigid Body), each a
    /// body where it is, joined at its bone to the next one up the skeleton; it starts moving as the animation moved them.
    /// The hitboxes follow it; a shot that hits a part hits its hitbox. Characters walk through it. The entity is the one
    /// with the Model and the Animator.
    /// </summary>
    public static unsafe class Ragdoll
    {
        /// <summary>
        /// The model's ragdoll, pushed by impulse (N s: a 75 kg body moved 1 m/s by 75) at point in the world (the part
        /// nearest to it takes it). False: no game runs, the entity has no animated model, or fewer than two hitboxes.
        /// </summary>
        public static bool Start(Entity model, Vector3 impulse, Vector3 point)
        {
            return Interop.Game->Ragdoll_Start(model.Id, &impulse, &point) != 0;
        }

        /// <summary>
        /// Start, falling slower. gravity: of the world's (below 1: the whole fall slower, as in slow motion; it keeps it).
        /// slump: seconds its joints hold the pose it had, at most muscle N m (a 75 kg body stands with about 250), fading
        /// to nothing: the knees give way and it sags, rather than dropping as a sack. 0: limp at once.
        /// </summary>
        public static bool Start(Entity model, Vector3 impulse, Vector3 point, float gravity, float slump, float muscle)
        {
            return Interop.Game->Ragdoll_StartFalling(model.Id, &impulse, &point, gravity, slump, muscle) != 0;
        }

        /// <summary>Gone: its animator poses the model again. False: it had none.</summary>
        public static bool Stop(Entity model) => Interop.Game->Ragdoll_Stop(model.Id) != 0;

        /// <summary>It has a ragdoll.</summary>
        public static bool IsActive(Entity model) => Interop.Game->Ragdoll_IsActive(model.Id) != 0;

        /// <summary>Its ragdoll has come to rest (every part asleep). False also without one.</summary>
        public static bool IsResting(Entity model)
        {
            int resting = 0;
            return Interop.Game->Ragdoll_IsResting(model.Id, &resting) != 0 && resting != 0;
        }

        /// <summary>
        /// A bone of it (spine_03: the part that moves it) pulled toward target in the world, at most maxSpeed m/s: call it
        /// each frame while it is pulled. False: no ragdoll, or no such bone.
        /// </summary>
        public static bool Pull(Entity model, string bone, Vector3 target, float maxSpeed)
        {
            fixed (char* chars = bone)
                return Interop.Game->Ragdoll_Pull(model.Id, chars, bone.Length, &target, maxSpeed) != 0;
        }

        /// <summary>
        /// No ragdoll collides with this entity's body from now on: something narrow that a limb would get caught on (a
        /// lift's railings), while the characters still do. False: it has no body.
        /// </summary>
        public static bool PassThrough(Entity entity) => Interop.Game->Ragdoll_PassThrough(entity.Id) != 0;
    }
}
