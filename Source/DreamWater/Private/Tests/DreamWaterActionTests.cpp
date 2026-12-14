// Copyright DreamMoon. All Rights Reserved.

#include "DreamWaterInteraction.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "DreamWaterBody.h"
#include "DreamWaterContactTestListener.h"
#include "DreamWaterHydro.h"
#include "DreamWaterLanding.h"
#include "DreamWaterRipples.h"
#include "DreamWaterSurface.h"
#include "DreamWaterfall.h"
#include "DreamWaterfallMeshComponent.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

namespace DreamWater::JourneyTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	static ADreamWaterSurface* Pond(UWorld& W, FVector Location = FVector::ZeroVector)
	{
		const FTransform At(Location);
		auto* PondActor = W.SpawnActorDeferred<ADreamWaterSurface>(ADreamWaterSurface::StaticClass(),At);
		if (!PondActor) return nullptr;
		PondActor->Extent = FVector2D(1600.,1200.);
		PondActor->GridSpacing = 180.f;
		PondActor->WaveHeight = 0.f;
		PondActor->WeatherInfluence = 0.f;
		PondActor->WaterBody->Depth = 155.f;
		PondActor->WaterBody->bHold = true;
		PondActor->FinishSpawning(At);
		PondActor->SetWaveTime(0.f,true);
		return PondActor;
	}

	static UDreamWaterInteractionComponent* Attach(UWorld& W, EDreamWaterContactMode Mode)
	{
		AActor* Carrier = W.SpawnActor<AActor>();
		if (!Carrier) return nullptr;
		auto* Probe = NewObject<UDreamWaterInteractionComponent>(Carrier);
		Carrier->SetRootComponent(Probe);
		Probe->ContactMode = Mode;
		Probe->Pontoons[0].Radius = 10.f;
		Probe->WakeSpacing = 19.f;
		Probe->RegisterComponent();
		return Probe;
	}

	static void Place(UDreamWaterInteractionComponent& Sensor, FVector P, float Dt = .05f)
	{
		Sensor.SetWorldLocation(P);
		Sensor.TickComponent(Dt,LEVELTICK_All,&Sensor.PrimaryComponentTick);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterStepTest, "DreamWater.Interaction.Strokes", DreamWater::JourneyTests::Flags)
bool FDreamWaterStepTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::JourneyTests;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game,false);
	if (!TestNotNull(TEXT("interactive world"),World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Lake = Pond(*World);
	if (!TestNotNull(TEXT("flat water"),Lake)) return false;
	for (auto Mode : {EDreamWaterContactMode::Foot,EDreamWaterContactMode::Hand,
		EDreamWaterContactMode::Paddle,EDreamWaterContactMode::Torso})
	{
		auto* Probe = Attach(*World,Mode);
		if (!TestNotNull(TEXT("limb contact"),Probe)) return false;
		float Depth = -1.f;
		FVector Current(1.,1.,1.);
		Place(*Probe,{0.,0.,44.});
		TestFalse(TEXT("no reading on a dry foot"),Probe->GetContactWater(Depth,Current));
		TestTrue(TEXT("clear stale data"),Depth == 0.f && Current.IsZero());
		Place(*Probe,{2.,0.,3.});
		TestTrue(TEXT("shallow contact reports the whole water column"),Probe->GetContactWater(Depth,Current));
		TestTrue(TEXT("reports bed depth in centimetres"), Depth > 145.f && Depth < 165.f);
		TestEqual(TEXT("one touch, one primary event"),Probe->GetSplashCount(),1);
		for (int32 I=0; I<30; ++I) Place(*Probe,{2.,0.,3.});
		TestEqual(TEXT("resting in water emits no pulses"),Probe->GetSplashCount(),1);
		for (int32 I=1; I<=12; ++I) Place(*Probe,{2.+8.*I,0.,2.});
		const int32 After = Probe->GetSplashCount();
		TestTrue(TEXT("travel creates a bounded wake"),After > 1 && After <= 6);
		Place(*Probe,{98.,0.,40.});
		TestFalse(TEXT("lifted arm clears immersion"),Probe->IsInWater());
		TestEqual(TEXT("leaving does not replay the strike"),Probe->GetSplashCount(),After);
		Place(*Probe,{98.,0.,-82.},.45f);
		TestEqual(TEXT("a long time discontinuity is not a slam"),Probe->GetSplashCount(),After);
		for (int32 I=0; I<10; ++I) Place(*Probe,{100.+8.*I,0.,-82.});
		TestEqual(TEXT("a deeply submerged limb makes no surface trail"),Probe->GetSplashCount(),After);
		Probe->ResetInteraction();
		TestFalse(TEXT("reset clears the wet owner"),Probe->GetContactWater(Depth,Current));
		Lake->ClearRipples();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterContactRecordTest, "DreamWater.Interaction.ContactRecord", DreamWater::JourneyTests::Flags)
bool FDreamWaterContactRecordTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::JourneyTests;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game,false);
	if (!TestNotNull(TEXT("local contact world"),World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Lake = Pond(*World);
	auto* Probe = Attach(*World,EDreamWaterContactMode::Foot);
	if (!TestNotNull(TEXT("flat water"),Lake) || !TestNotNull(TEXT("foot"),Probe)) return false;
	Lake->FlowSpeed = 25.f;
	Probe->Activate(true);
	Probe->Pontoons.Insert(FDreamWaterPontoon(),0);
	Probe->Pontoons[0].Offset = FVector(0.,0.,250.);
	TStrongObjectPtr<UDreamWaterContactTestListener> Listener(NewObject<UDreamWaterContactTestListener>());
	auto* Sink = Listener.Get();
	Probe->OnDisturbance.AddDynamic(Sink,&UDreamWaterContactTestListener::HandleLegacy);
	Probe->OnWaterContact.AddDynamic(Sink,&UDreamWaterContactTestListener::HandleContact);

	const FVector Start(0.,0.,44.), End(2.,3.,3.);
	constexpr float Dt = .05f;
	Place(*Probe,Start,Dt);
	World->TimeSeconds = 1234.125;
	FDreamWaterSample Before;
	if (!TestTrue(TEXT("sample the current before contact"),Lake->SampleHullWater(End,nullptr,Before))) return false;
	TestTrue(TEXT("nonzero reference current"),Before.Velocity.Size2D() > 1.);
	Place(*Probe,End,Dt);
	if (!TestEqual(TEXT("one record"),Sink->Records.Num(),1) || !TestEqual(TEXT("one old event"),Sink->Legacy.Num(),1)) return false;
	TestEqual(TEXT("one primary ripple"),Probe->GetSplashCount(),1);
	const FDreamWaterContactRecord R = Sink->Records[0];
	const FDreamWaterContactRecord& Old = Sink->Legacy[0];
	TestTrue(TEXT("actual source, receiver and nonzero index"),R.Source.Get() == Probe && R.Surface.Get() == Lake && R.PontoonIndex == 1);
	TestTrue(TEXT("entry metadata matches both delegates"),R.Kind == EDreamWaterContactMode::Foot && R.Kind == Old.Kind
		&& R.bEntry && Old.bEntry && R.bRippleApplied && R.Surface == Old.Surface);
	TestEqual(TEXT("world game seconds"),R.WorldSeconds,World->GetTimeSeconds());
	TestTrue(TEXT("surface hit in world cm"),R.Position.Equals(FVector(End.X,End.Y,Before.Height),1.e-4) && R.Position == Old.Position);
	TestTrue(TEXT("point motion minus current in cm/s"),R.RelativeVelocity.Equals((End-Start)/double(Dt) - Before.Velocity,1.e-4));
	TestTrue(TEXT("entry radius and old displacement in cm"),FMath::IsNearlyEqual(R.RadiusCm,15.5f) && R.ImpulseCm > 0.f && R.ImpulseCm == Old.ImpulseCm);

	// Compare the actual pressure against a single reference impulse, not just event counts.
	// 直接比较实际水面位移，避免两个事件各注入一次却只记一次计数。
	FDreamWaterSample Actual, Reference;
	if (!TestTrue(TEXT("read the entry wave"),Lake->SampleWater(R.Position,Actual))) return false;
	Lake->ClearRipples();
	if (!TestTrue(TEXT("apply the same pressure once"),Lake->SplashAt(R.Position,R.RadiusCm,R.ImpulseCm))
		|| !TestTrue(TEXT("reference height"),Lake->SampleWater(R.Position,Reference))) return false;
	TestTrue(TEXT("one injection with both listeners"),FMath::Abs(Reference.Height - Before.Height) > .01f
		&& FMath::IsNearlyEqual(Reference.Height,Actual.Height,.001f));
	for (int32 I=0; I<6; ++I) Place(*Probe,End);
	TestEqual(TEXT("no playback while resting"),Sink->Records.Num(),1);

	Lake->ClearRipples();
	Probe->ResetInteraction();
	Probe->bRipples = false;
	Place(*Probe,Start);
	Place(*Probe,End);
	TestTrue(TEXT("immersion survives disabled ripples"),Probe->IsInWater());
	TestEqual(TEXT("no report with ripples disabled"),Sink->Records.Num(),1);
	Probe->ResetInteraction();
	Probe->bRipples = true;
	Lake->bInteractive = false;
	Place(*Probe,Start);
	Place(*Probe,End);
	TestEqual(TEXT("no report with interaction disabled"),Sink->Records.Num(),1);
	TestEqual(TEXT("old callback keeps its acceptance rules"),Sink->Legacy.Num(),1);

	// A hull already in the water reports travel, not a second entry.
	// 船体从水中起步，检查已浸没触点的非入水尾波。
	Lake->bInteractive = true;
	Probe->ContactMode = EDreamWaterContactMode::Hull;
	Probe->Pontoons.RemoveAt(0);
	Probe->ResetInteraction();
	Place(*Probe,FVector::ZeroVector,Dt);
	const FVector Along(24.,0.,0.);
	if (!TestTrue(TEXT("hull reference water"),Lake->SampleHullWater(Along,Probe->GetOwner(),Before))) return false;
	Place(*Probe,Along,Dt);
	if (!TestEqual(TEXT("one new wake record"),Sink->Records.Num(),2) || !TestEqual(TEXT("one new legacy wake"),Sink->Legacy.Num(),2)) return false;
	const auto& Wake = Sink->Records.Last();
	TestTrue(TEXT("hull travel uses the same current and event type"),!Wake.bEntry && !Sink->Legacy.Last().bEntry
		&& Wake.Kind == EDreamWaterContactMode::Hull && Wake.PontoonIndex == 0
		&& Wake.RelativeVelocity.Equals(Along/double(Dt) - Before.Velocity,1.e-4));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterContactCallbacksTest, "DreamWater.Interaction.ContactCallbacks", DreamWater::JourneyTests::Flags)
bool FDreamWaterContactCallbacksTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::JourneyTests;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game,false);
	if (!TestNotNull(TEXT("callback world"),World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ADreamWaterSurface* Lake = Pond(*World);
	auto* Probe = Attach(*World,EDreamWaterContactMode::Hand);
	if (!TestNotNull(TEXT("flat water"),Lake) || !TestNotNull(TEXT("hands"),Probe)) return false;
	Probe->Activate(true);
	Probe->Pontoons.AddDefaulted();
	Probe->Pontoons[1].Radius = 10.f;
	Probe->Pontoons[1].Offset = FVector(0.,80.,0.);
	TStrongObjectPtr<UDreamWaterContactTestListener> Listener(NewObject<UDreamWaterContactTestListener>());
	auto* Sink = Listener.Get();
	Probe->OnDisturbance.AddDynamic(Sink,&UDreamWaterContactTestListener::HandleLegacy);
	Probe->OnWaterContact.AddDynamic(Sink,&UDreamWaterContactTestListener::HandleContact);
	const FVector Start(0.,0.,44.), End(2.,0.,3.);
	auto Strike = [&]()
	{
		Probe->ResetInteraction();
		Lake->ClearRipples();
		Sink->Records.Reset();
		Sink->Legacy.Reset();
		Place(*Probe,Start);
		Place(*Probe,End);
	};

	// A nested tick must not clear immersion or consume another contact.
	// 嵌套调用不能推进下一帧，也不能清空当前帧的浸没状态。
	Sink->AfterRecord = [&]()
	{
		Place(*Probe,Start);
		Probe->SetWorldLocation(End);
	};
	Strike();
	TestTrue(TEXT("nested tick suppressed"),Probe->IsInWater() && Probe->GetSplashCount() == 2);
	TestTrue(TEXT("both accepted points reported once"),Sink->Records.Num() == 2 && Sink->Legacy.Num() == 2);
	Sink->AfterRecord = [&]() { Probe->ResetInteraction(); };
	Strike();
	TestTrue(TEXT("reset cancels the rest of the batch"),Sink->Records.Num() == 1 && Sink->Legacy.Num() == 1
		&& !Probe->IsInWater() && Probe->GetSplashCount() == 0);
	Sink->AfterRecord = [&]() { Probe->DestroyComponent(); };
	Strike();
	TestTrue(TEXT("component deletion cancels pending callbacks"),Sink->Records.Num() == 1 && Sink->Legacy.Num() == 1);

	Probe = Attach(*World,EDreamWaterContactMode::Foot);
	if (!TestNotNull(TEXT("second sensor"),Probe)) return false;
	Probe->Activate(true);
	Probe->OnDisturbance.AddDynamic(Sink,&UDreamWaterContactTestListener::HandleLegacy);
	Probe->OnWaterContact.AddDynamic(Sink,&UDreamWaterContactTestListener::HandleContact);
	Sink->AfterRecord = nullptr;
	Sink->AfterLegacy = [&]() { Lake->Destroy(); };
	Strike();
	TestTrue(TEXT("a legacy callback can remove the receiver"),Sink->Legacy.Num() == 1 && Sink->Records.IsEmpty());
	return true;
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterContactServerTest, "DreamWater.Interaction.ContactServer", DreamWater::JourneyTests::Flags)
bool FDreamWaterContactServerTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::JourneyTests;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game,false);
	if (!TestNotNull(TEXT("isolated net mode world"),World)) return false;
	const auto InitialType = World->WorldType;
	ON_SCOPE_EXIT { World->WorldType = InitialType; World->DestroyWorld(false); };
	ADreamWaterSurface* Lake = Pond(*World);
	auto* Probe = Attach(*World,EDreamWaterContactMode::Paddle);
	if (!TestNotNull(TEXT("flat water"),Lake) || !TestNotNull(TEXT("paddle"),Probe)) return false;

	// Use the engine's driverless PIE fallback on this transient world only.
	// 仅改变此临时世界的网络模式，覆盖专服分支，不启动网络连接。
	World->WorldType = EWorldType::PIE;
	World->SetPlayInEditorInitialNetMode(NM_DedicatedServer);
	if (!TestTrue(TEXT("dedicated server branch"),World->GetNetMode() == NM_DedicatedServer)) return false;
	Probe->Activate(true);
	TStrongObjectPtr<UDreamWaterContactTestListener> Listener(NewObject<UDreamWaterContactTestListener>());
	auto* Sink = Listener.Get();
	Probe->OnDisturbance.AddDynamic(Sink,&UDreamWaterContactTestListener::HandleLegacy);
	const FVector Start(0.,0.,44.), End(2.,0.,3.);
	FDreamWaterSample Before, After;
	if (!TestTrue(TEXT("server rest height"),Lake->SampleWater(End,Before))) return false;
	Place(*Probe,Start);
	Place(*Probe,End);
	TestTrue(TEXT("old server behavior with no contact listener"),Probe->IsInWater() && Sink->Legacy.IsEmpty() && Probe->GetSplashCount() == 0);
	Probe->ResetInteraction();
	Probe->OnWaterContact.AddDynamic(Sink,&UDreamWaterContactTestListener::HandleContact);
	Place(*Probe,Start);
	Place(*Probe,End);
	if (!TestEqual(TEXT("server reports once"),Sink->Records.Num(),1)) return false;
	const auto& R = Sink->Records[0];
	TestTrue(TEXT("server reports an accepted paddle hit only"),R.Source.Get() == Probe && R.Surface.Get() == Lake
		&& R.Kind == EDreamWaterContactMode::Paddle && R.bEntry && !R.bRippleApplied && R.ImpulseCm > 0.f);
	TestTrue(TEXT("no server wave or visual event"),Lake->SampleWater(End,After) && Before.Height == After.Height
		&& Sink->Legacy.IsEmpty() && Probe->GetSplashCount() == 0);
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterFootFanTest, "DreamWater.Interaction.FootFan", DreamWater::JourneyTests::Flags)
bool FDreamWaterFootFanTest::RunTest(const FString& Parameters)
{
	FDreamWaterRipples Boot, Reference;
	FDreamWaterContact Foot;
	Foot.bStroke = Foot.bReturnSpray = true;
	Foot.Forward = FVector2f(1.f,0.f);
	Foot.Side = 1.f;
	Foot.Speed = 134.f;
	Foot.Radius = Foot.Spacing = 10.f;
	Boot.Impulse(FVector2D::ZeroVector,15.f,3.f,Foot);
	Reference.Impulse(FVector2D::ZeroVector,15.f,3.f);
	const auto Crests = Boot.GetCrests();
	if (!TestEqual(TEXT("one moving boot makes two visible flanks"),Crests.Num(),2)) return false;
	TestTrue(TEXT("flanks clear the submerged boot"), Crests[0].Origin.Y > 5.f && Crests[1].Origin.Y < -5.f
		&& FVector2f::DotProduct(Crests[0].Out,Crests[1].Out) < -.999f);
	TestTrue(TEXT("the optical split conserves its budget"), Crests[0].Weight + Crests[1].Weight <= 1.101f);
	TestTrue(TEXT("the sheet lip clears the boot within a bounded step"),
		FMath::IsWithinInclusive(FMath::Square(Crests[0].EjectionSpeed()) / (2.f * Crests[0].Gravity),2.f,9.1f));
	for (double X : {-15.,0.,15.})
	{
		const FVector2D P(X,0.);
		TestTrue(TEXT("only one pressure impulse"), Boot.Sample(P).Equals(Reference.Sample(P),1.e-5f));
	}
	FDreamWaterRipples Still;
	Foot.Speed = 5.f;
	Still.Impulse(FVector2D::ZeroVector,15.f,3.f,Foot);
	TestEqual(TEXT("a stationary leg emits no fan"), Still.GetCrests().Num(),0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterCabinTest, "DreamWater.Interaction.HullExclusion", DreamWater::JourneyTests::Flags)
bool FDreamWaterCabinTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::JourneyTests;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game,false);
	if (!TestNotNull(TEXT("boat test world"),World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Lake = Pond(*World);
	auto* Hull = Attach(*World,EDreamWaterContactMode::Hull);
	auto* Foot = Attach(*World,EDreamWaterContactMode::Foot);
	if (!Lake || !Hull || !Foot) { AddError(TEXT("cabin fixture")); return false; }
	auto* Box = NewObject<UDreamWaterDryVolumeComponent>(Hull->GetOwner());
	Box->SetupAttachment(Hull);
	Box->Extent = FVector(152.,71.,48.);
	Box->bHullInterior = true;
	Box->RegisterComponent();
	Hull->Pontoons.SetNum(4);
	int32 Index = 0;
	for (double X : {-89.,89.})
	{
		for (double Y : {-38.,38.})
		{
			auto& P = Hull->Pontoons[Index++];
			P.Offset = FVector(X,Y,0.);
			P.Radius = 23.f;
		}
	}
	Place(*Hull,{0.,0.,0.});
	Place(*Foot,{0.,0.,28.});
	Place(*Foot,{0.,0.,0.});
	TestTrue(TEXT("the enclosing hull still senses displacement"),Hull->IsInWater());
	TestFalse(TEXT("passenger stands in air"),Foot->IsInWater());
	TestEqual(TEXT("no dry splash"),Foot->GetSplashCount(),0);
	for (int32 I = 0; I < 22; ++I)
	{
		Hull->SetWorldRotation(FRotator(0.,I * 1.12,0.));
		Place(*Hull,{14.*I, .13*I*I, 0.});
	}
	TestTrue(TEXT("pontoons on a turning skiff displace water"),Hull->GetSplashCount() > 2);
	Place(*Foot,{0.,0.,34.});
	Place(*Foot,{0.,0.,31.});
	Place(*Foot,{0.,0.,1.});
	TestTrue(TEXT("the cabin did not leave a hole behind"),Foot->IsInWater());
	TestEqual(TEXT("passenger can strike free water afterwards"),Foot->GetSplashCount(),1);

	// Probe centres are wet for buoyancy at +/-38 cm. The normal pressure
	// offset lands at +/-60, inside this cabin. A thin second hull to port
	// and a dock wall to starboard must stop us moving the impact past them.
	Hull->SetWorldRotation(FRotator::ZeroRotator);
	Place(*Hull,{0.,430.,0.});
	auto* Wider = NewObject<UDreamWaterDryVolumeComponent>(Hull->GetOwner());
	Wider->SetupAttachment(Hull);
	Wider->Extent = FVector(151.,72.,43.);
	Wider->bHullInterior = true;
	Wider->SetRelativeScale3D(FVector(1.,1.12,1.));
	Wider->SetRelativeRotation(FRotator(0.,0.,5.));
	Wider->RegisterComponent();
	UDreamWaterDryVolumeComponent* Walls[2];
	for (int32 I = 0; I < 2; ++I)
	{
		auto* Wall = Walls[I] = NewObject<UDreamWaterDryVolumeComponent>(Foot->GetOwner());
		Wall->SetupAttachment(Foot);
		Wall->Extent = FVector(530.,1.,48.);
		Wall->bHullInterior = I == 0;
		Wall->RegisterComponent();
		Wall->SetWorldLocation(FVector(0.,430. + (I ? 66. : -66.),0.));
	}
	const int32 Before = Hull->GetSplashCount();
	for (int32 I = 1; I <= 10; ++I) { Place(*Hull,{14.*I,430.,0.}); }
	TestTrue(TEXT("moored between the walls, the hull still floats"), Hull->IsInWater());
	TestEqual(TEXT("no projected impact through a foreign exclusion"), Hull->GetSplashCount(), Before);
	for (auto* Wall : Walls) { Wall->bEnabled = false; }
	for (int32 I = 11; I <= 20; ++I) { Place(*Hull,{14.*I,430.,0.}); }
	TestTrue(TEXT("pressure clears both moving cabin volumes"), Hull->GetSplashCount() > Before + 2);
	TestFalse(TEXT("direct splashes still obey the cabin"), Lake->SplashAt(Hull->GetComponentLocation(),35.f,3.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterLandingTest, "DreamWater.Wake.SprayReturn", DreamWater::JourneyTests::Flags)
bool FDreamWaterLandingTest::RunTest(const FString& Parameters)
{
	FDreamWaterContact Contact;
	Contact.Forward = FVector2f(1,0);
	Contact.Radius = 28.f;
	Contact.Speed = 317.f;
	Contact.Spacing = 24.f;
	Contact.Side = 1.f;
	Contact.bReturnSpray = true;
	FDreamWaterRipples A, B;
	A.Impulse(FVector2D(0.,0.),33.f,5.f,Contact);
	Contact.bReturnSpray = false;
	B.Impulse(FVector2D(0.,0.),33.f,5.f,Contact);
	if (!TestEqual(TEXT("a breaking crest"),A.GetCrests().Num(),1)
		|| !TestEqual(TEXT("same emission without secondary impacts"),B.GetCrests().Num(),1)) return false;
	bool bChanged = false;
	int32 Valid = 0;
	for (int32 I : {3,19})
	{
		DreamWater::Landing::FReturn Hit;
		if (!DreamWater::Landing::ReturnOf(A.GetCrests()[0],I,Hit)) continue;
		++Valid;
		TestTrue(TEXT("a returning cluster carries finite residual energy"),
			Hit.Seconds > .08 && Hit.Seconds < .87 && Hit.Strength > 0.f && Hit.Strength < .5f && Hit.Radius < 20.f);
		TestFalse(TEXT("baseline disabled"),DreamWater::Landing::ReturnOf(B.GetCrests()[0],I,Hit));
	}
	TestTrue(TEXT("at least one returning drop stays inside the sheet"),Valid != 0);
	for (int32 N=0; N<45; ++N)
	{
		A.Advance(1.f/60.f,FVector2D::ZeroVector);
		B.Advance(1.f/60.f,FVector2D::ZeroVector);
		for (int32 I : {3,19})
		{
			if (!A.GetCrests().Num()) continue;
			const auto& C = A.GetCrests()[0];
			DreamWater::Landing::FReturn Hit;
			if (!DreamWater::Landing::ReturnOf(C,I,Hit)) continue;
			const FVector2D At = A.Origin + FVector2D(C.Origin + Hit.Offset);
			bChanged |= FMath::Abs(A.Sample(At).X-B.Sample(At).X) > .004f;
		}
	}
	TestTrue(TEXT("landing actually writes the wave field"),bChanged);
	TestEqual(TEXT("the splash cannot recursively shed daughters"),A.GetCrests().Num(),1);
	TestEqual(TEXT("the aftershock cannot extend the cache lifetime"),A.Idle,B.Idle);
	TestTrue(TEXT("the landing cannot scroll a tail"),A.Origin.Equals(B.Origin,.001));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterFallTest, "DreamWater.Falls.Impact", DreamWater::JourneyTests::Flags)
bool FDreamWaterFallTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::JourneyTests;
	TestEqual(TEXT("dry lip"),ADreamWaterfall::FlightSeconds(0.f,980.f),0.f);
	TestEqual(TEXT("zero gravity"),ADreamWaterfall::FlightSeconds(300.f,0.f),0.f);
	TestNearlyEqual(TEXT("a one second fall"),ADreamWaterfall::FlightSeconds(490.f,980.f),1.f);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game,false);
	if (!TestNotNull(TEXT("fall world"),World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Pool = Pond(*World);
	auto* Fall = World->SpawnActor<ADreamWaterfall>(FVector(0.,0.,490.),FRotator::ZeroRotator);
	if (!Pool || !Fall) { AddError(TEXT("fall actors")); return false; }
	Fall->Basin = Pool;
	Fall->LipSpeed = 210.f;
	Fall->Drop = 700.f;
	Fall->Flow = 1.f;
	for (int32 I=0; I<60; ++I) Fall->Tick(.0333333f);
	const FVector Hit = Fall->GetLandingPoint();
	TestTrue(TEXT("target pool overrides fallback drop"),FMath::Abs(Hit.Z) < 17.);
	TestTrue(TEXT("ballistic travel follows speed"),FMath::IsNearlyEqual(Hit.X,210.,12.));
	TestTrue(TEXT("impact wets the surroundings"),Fall->GetRockWetness() > .78f && Fall->MistAt(Hit + FVector(0.,0.,50.)) > 0.f);
	TestTrue(TEXT("no mist at a distant camp"),Fall->MistAt(Hit + FVector(8000.,0.,0.)) == 0.f);
	Fall->Flow = .25f;
	Fall->Tick(.03f);
	TestTrue(TEXT("a slower jet lands closer"),Fall->GetLandingPoint().X < .68*Hit.X);
	Fall->Flow = 0.f;
	Fall->Tick(.04f);
	TestTrue(TEXT("the last water remains airborne"),Fall->MistAt(Fall->GetLandingPoint()+FVector(0.,0.,50.)) > 0.f);
	for (int32 I=0; I<40; ++I) Fall->Tick(.05f);
	TestEqual(TEXT("spray stops after the last sheet"),Fall->MistAt(Fall->GetLandingPoint()),0.f);
	TestTrue(TEXT("wet stone fades later than the mist"),Fall->GetRockWetness() > 0.f);
	for (int32 I=0; I<240; ++I) Fall->Tick(.10f);
	TestTrue(TEXT("wetness recedes"),Fall->GetRockWetness() < .25f);

	auto* Reach = Pond(*World,{0.,0.,490.});
	if (!TestNotNull(TEXT("feeder sheet"), Reach)) return false;
	Reach->FlowSpeed = 224.f;
	Fall->Upstream = Reach;
	Fall->Flow = 1.f;
	auto Settle = [Fall]() { for (int32 I=0; I<36; ++I) Fall->Tick(.05f); };
	auto Mist = [Fall]() { return Fall->MistAt(Fall->GetLandingPoint() + FVector(0.,0.,50.)); };
	Settle();
	TestTrue(TEXT("the upstream current reaches the ledge"), Mist() > 0.f && Fall->GetLandingPoint().X > 215.);
	Reach->SetActorLocation(FVector(0.,0.,478.));
	Settle();
	TestTrue(TEXT("water thins across the lip"), Mist() > 0.f && Fall->GetLandingPoint().X < 192.);
	Reach->SetActorLocation(FVector(0.,0.,412.));
	Settle();
	TestEqual(TEXT("a moving stream below the ledge cannot feed the fall"), Mist(), 0.f);
	Reach->SetActorLocation(FVector(0.,0.,760.));
	Settle();
	TestEqual(TEXT("the lip cannot draw through the bottom of a raised channel"), Mist(), 0.f);
	Reach->SetActorLocation(FVector(0.,0.,490.));
	Settle();
	TestTrue(TEXT("the fall restarts when the upstream level returns"), Mist() > 0.f);
	Reach->FlowSpeed = -215.f;
	Settle();
	TestEqual(TEXT("a reverse current cuts the supply"), Mist(), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamWaterFallReceiverTest, "DreamWater.Falls.Receiver", DreamWater::JourneyTests::Flags)
bool FDreamWaterFallReceiverTest::RunTest(const FString& Parameters)
{
	using namespace DreamWater::JourneyTests;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("fall receiver world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Pool = Pond(*World);
	auto* Fall = World->SpawnActor<ADreamWaterfall>(FVector(0., 0., 490.), FRotator::ZeroRotator);
	if (!Pool || !Pool->WaterBody || !Fall) { AddError(TEXT("missing receiver fixture")); return false; }
	auto* Mesh = Cast<UDreamWaterfallMeshComponent>(Fall->GetRootComponent());
	if (!TestNotNull(TEXT("published sheet"), Mesh)) { return false; }
	Fall->LipSpeed = 210.f;
	Fall->Drop = 700.f;
	Fall->Width = 96.f;
	auto Settle = [Fall]() { for (int32 I = 0; I < 40; ++I) { Fall->Tick(.05f); } };
	// The narrow jet travels independently of its wind-blown spray. Test
	// the mist in the plume, including when the plume should be absent.
	auto Mist = [Fall, Mesh]()
	{
		const FVector P = FVector(Mesh->Frame().Wind) * .29 + FVector(0., 0., 50.);
		return Fall->MistAt(Fall->GetLandingPoint() + Fall->GetActorTransform().TransformVector(P));
	};
	auto FreeSheet = [Mesh]()
	{
		const auto& F = Mesh->Frame();
		return F.Youngest < F.Oldest && F.Oldest == 1.f && F.Discharge > 0.f && !F.HasImpact()
			&& F.Mist == 0.f && F.Impact == 0.f && FMath::IsNearlyEqual(F.Height(), 700.f, .01f);
	};
	// Measure the real disturbance against the ripple-free column. A dry
	// centre can leave wet side lanes, so an empty scan is not a pass.
	auto Peak = [Pool](double X)
	{
		float Max = -1.f;
		for (int32 I = -16; I <= 16; I += 4)
		{
			for (int32 J = -44; J <= 44; J += 4)
			{
				const FVector P(X + I, J, Pool->GetActorLocation().Z);
				FDreamWaterSample Base, Wave;
				if (Pool->SampleHullWater(P, nullptr, Base) && Pool->SampleWater(P, Wave))
				{
					Max = FMath::Max(Max, FMath::Abs(Wave.Height - Base.Height));
				}
			}
		}
		return Max;
	};

	Settle();
	const FVector End = Fall->GetLandingPoint();
	AddInfo(FString::Printf(TEXT("Receiver width=%.2f wind=(%s) point=%s mistAtLanding=%.4f mistInPlume=%.4f"),
		Mesh->Frame().Width, *Mesh->Frame().Wind.ToString(), *End.ToString(), Fall->MistAt(End + FVector(0., 0., 50.)), Mist()));
	TestTrue(TEXT("an unassigned fall retains its manual drop and spray"),
		FMath::Abs(End.Z + 210.) < .01 && Mist() > 0.f && Mesh->Frame().HasImpact());
	TestEqual(TEXT("a nearby unassigned pond is undisturbed"), Peak(End.X), 0.f);
	Fall->Basin = Pool;
	Settle();
	const FVector Hit = Fall->GetLandingPoint();
	AddInfo(FString::Printf(TEXT("Caught at %s spray=%.4f peak=%.4f"), *Hit.ToString(), Mist(), Peak(Hit.X)));
	TestTrue(TEXT("the assigned pond receives both spray and a measured ripple"),
		FMath::Abs(Hit.Z) < .01 && Hit.X < End.X && Mist() > 0.f && Peak(Hit.X) > .05f);

	Pool->ClearRipples();
	FDreamWaterState Level;
	Pool->WaterBody->Rules.MaxDrop = 200.f;
	Level.LevelOffset = -Pool->WaterBody->Depth;
	Pool->WaterBody->SetState(Level);
	FDreamWaterSample Probe;
	const float Wet = Fall->GetRockWetness();
	Settle();
	TestTrue(TEXT("draining the pool leaves the falling sheet but removes the impact"),
		!Pool->SampleHullWater(Hit, nullptr, Probe) && FreeSheet() && Mist() == 0.f);
	TestTrue(TEXT("wet rock decays without a reset"), Fall->GetRockWetness() > 0.f && Fall->GetRockWetness() < Wet);

	Level.LevelOffset = 0.f;
	Pool->WaterBody->SetState(Level);
	Pool->SetActorLocation(FVector(0., Pool->Extent.Y + 15., 0.));
	Settle();
	TestTrue(TEXT("the centre misses while the side of the jet overlaps a live pool"),
		!Pool->SampleHullWater(End, nullptr, Probe) && Pool->SampleHullWater(End + FVector(0., 30., 0.), nullptr, Probe));
	TestTrue(TEXT("no phantom impact or off-axis pulses"), FreeSheet() && Mist() == 0.f && Peak(End.X) == 0.f);

	// The nominal and corrected endpoints lie on opposite sides of a bank.
	// 先让落差估算点在潭内而真实落点在岸上，再反过来。
	const double Bank = .5 * (End.X + Hit.X);
	Pool->SetActorLocation(FVector(Bank + Pool->Extent.X, 0., 0.));
	Settle();
	TestTrue(TEXT("a wet first guess cannot authorize a missed final column"),
		Pool->SampleHullWater(End, nullptr, Probe) && !Pool->SampleHullWater(Hit, nullptr, Probe)
		&& FreeSheet() && Mist() == 0.f && Peak(End.X) == 0.f);
	Pool->SetActorLocation(FVector(Bank - Pool->Extent.X, 0., 0.));
	Settle();
	TestTrue(TEXT("a narrow pond catches the jet despite a dry first guess"),
		!Pool->SampleHullWater(End, nullptr, Probe) && Fall->GetLandingPoint().Equals(Hit, .01)
		&& Mist() > 0.f && Peak(Hit.X) > .05f);

	Pool->ClearRipples();
	Pool->SetActorLocation(FVector(0., 0., 540.));
	Settle();
	const double PhantomX = Fall->LipSpeed * ADreamWaterfall::FlightSeconds(10.f, -World->GetGravityZ());
	TestTrue(TEXT("a drowned lip cannot emit an underwater curtain, crown, spray or impulse"),
		Mesh->Frame().Youngest == Mesh->Frame().Oldest && !Mesh->Frame().HasImpact() && Mist() == 0.f
		&& Fall->GetLandingPoint().Equals(Fall->GetActorLocation(), .01) && Peak(PhantomX) == 0.f);
	Pool->SetActorLocation(FVector(15. - Pool->Extent.X, 0., 540.));
	Fall->Tick(.05f);
	TestTrue(TEXT("a flooded lip stays hidden even when the manual endpoint is outside"),
		!Pool->SampleHullWater(End, nullptr, Probe) && Pool->SampleHullWater(Fall->GetActorLocation(), nullptr, Probe)
		&& Mesh->Frame().Youngest == Mesh->Frame().Oldest && Mist() == 0.f);
	Pool->SetActorLocation(FVector::ZeroVector);
	Fall->Tick(.05f);
	TestTrue(TEXT("the restarted front must travel before it can strike the pond"),
		Mesh->Frame().Oldest < 1.f && Mist() == 0.f && Peak(Hit.X) == 0.f);
	Settle();
	TestTrue(TEXT("restoring the pond re-enables real impacts"),
		Fall->GetLandingPoint().Equals(Hit, .01) && Mist() > 0.f && Peak(Hit.X) > .05f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
