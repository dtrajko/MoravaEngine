using System;
using System.Numerics;
using Morava;

public class SpikeThrower : Entity
{
    protected override void OnUpdate(float dt) => throw new InvalidOperationException("thrown on purpose");
}

public class SpikeEmpty : Entity
{
    protected override void OnCreate()
    {
        Quaternion turn = Quaternion.CreateFromAxisAngle(Vector3.UnitY, 0.5f);
        Log.Info($"axis-angle {turn}, times identity {Quaternion.Identity * turn}, normalized {Quaternion.Normalize(turn)}");
    }
}

// 10,000 calls into C++
public class SpikeCaller : Entity
{
    public int Found;
    protected override void OnUpdate(float dt)
    {
        for (int i = 0; i < 10000; i++)
            if (Exists) Found++;
    }
}

// 10,000 steps of C# alone: what scripts do between the calls
public class SpikeMath : Entity
{
    Vector3 position = new(1, 2, 3), velocity = new(0.1f, 0.2f, 0.3f);
    protected override void OnUpdate(float dt)
    {
        for (int i = 0; i < 10000; i++)
        {
            Vector3 toCenter = -position;
            velocity += toCenter * (dt / (1.0f + toCenter.LengthSquared()));
            position += velocity * dt;
        }
    }
}
