import XCTest
@testable import BuzzLinkCore

/// 用药共享模型向量（med-model-vectors.json）与规范编码/合并全序（BUZZLINK §8.8.2）。
final class MedicationModelTests: XCTestCase {

    private struct ModelVectors: Decodable {
        let schema: String
        let digest: [DigestVector]
        let merge: [MergeVector]
    }

    private struct DigestVector: Decodable {
        let comment: String?
        let plan: BuzzLinkMedicationPlan
        let canonicalHex: String
        let planDigest: String
    }

    private struct MergeVector: Decodable {
        let comment: String?
        let a: BuzzLinkMedicationEvent
        let b: BuzzLinkMedicationEvent
        let winner: String
    }

    private func loadVectors() throws -> ModelVectors {
        let url = try XCTUnwrap(Bundle.module.url(forResource: "med-model-vectors", withExtension: "json"))
        return try JSONDecoder().decode(ModelVectors.self, from: Data(contentsOf: url))
    }

    private func hexString(_ data: Data) -> String {
        data.map { String(format: "%02x", $0) }.joined()
    }

    func testDigestVectorsMatch() throws {
        let vectors = try loadVectors()
        XCTAssertEqual(vectors.schema, "med-vectors/1")
        XCTAssertGreaterThanOrEqual(vectors.digest.count, 2)
        for vector in vectors.digest {
            let bytes = try XCTUnwrap(MedicationPlanDigest.canonicalBytes(for: vector.plan),
                                      "向量 \(vector.comment ?? "") 规范序列化失败")
            XCTAssertEqual(hexString(bytes), vector.canonicalHex)
            XCTAssertEqual(MedicationPlanDigest.hex(MedicationPlanDigest.fnv1a32(bytes)), vector.planDigest)
            XCTAssertEqual(MedicationPlanDigest.planDigestHex(of: vector.plan), vector.planDigest)
            // 规范 JSON 可回读为等价计划
            let json = try vector.plan.canonicalJSONData()
            XCTAssertEqual(try JSONDecoder().decode(BuzzLinkMedicationPlan.self, from: json), vector.plan)
        }
    }

    func testCanonicalJSONMatchesVector1Bytes() throws {
        let vectors = try loadVectors()
        let plan = vectors.digest[0].plan
        let json = try plan.canonicalJSONData()
        let expected = #"{"planVersion":1,"slots":[{"slotId":"0123456789abcdef0123456789abcdef","label":"A","localTime":"08:00","daysMask":127,"enabled":true,"items":[{"itemId":"fedcba9876543210fedcba9876543210","name":"B","dose":""}]}]}"#
        XCTAssertEqual(String(decoding: json, as: UTF8.self), expected)
        XCTAssertEqual(json.count, 212)
    }

    func testDigestIgnoresPlanVersion() throws {
        let vectors = try loadVectors()
        var plan = vectors.digest[0].plan
        let original = MedicationPlanDigest.planDigestHex(of: plan)
        plan.planVersion = 99
        XCTAssertEqual(MedicationPlanDigest.planDigestHex(of: plan), original)
    }

    func testMergeVectorsMatch() throws {
        let vectors = try loadVectors()
        XCTAssertGreaterThanOrEqual(vectors.merge.count, 5)
        for vector in vectors.merge {
            XCTAssertTrue(vector.a.hasSameKey(as: vector.b))
            let cmp = vector.a.mergeCompare(to: vector.b)
            switch vector.winner {
            case "a":
                XCTAssertGreaterThan(cmp, 0, vector.comment ?? "")
                XCTAssertTrue(vector.a.isNewer(than: vector.b))
                XCTAssertLessThan(vector.b.mergeCompare(to: vector.a), 0)
            case "b":
                XCTAssertLessThan(cmp, 0, vector.comment ?? "")
                XCTAssertTrue(vector.b.isNewer(than: vector.a))
                XCTAssertGreaterThan(vector.b.mergeCompare(to: vector.a), 0)
            case "equal":
                XCTAssertEqual(cmp, 0, vector.comment ?? "")
                XCTAssertFalse(vector.a.isNewer(than: vector.b))
                XCTAssertFalse(vector.b.isNewer(than: vector.a))
            default:
                XCTFail("未知 winner=\(vector.winner)")
            }
        }
    }

    private func makePlan(
        label: String = "早餐后",
        localTime: String = "08:00",
        daysMask: Int = 127,
        items: [BuzzLinkMedicationItem]? = nil
    ) -> BuzzLinkMedicationPlan {
        let item = BuzzLinkMedicationItem(
            itemId: "fedcba9876543210fedcba9876543210", name: "维生素 D3", dose: "1 粒"
        )
        return BuzzLinkMedicationPlan(
            planVersion: 1,
            slots: [BuzzLinkMedicationSlot(
                slotId: "0123456789abcdef0123456789abcdef",
                label: label,
                localTime: localTime,
                daysMask: daysMask,
                enabled: true,
                items: items ?? [item]
            )]
        )
    }

    func testPlanValidationRejectsInvalid() {
        XCTAssertNoThrow(try makePlan().validate())
        XCTAssertThrowsError(try BuzzLinkMedicationPlan(planVersion: 1, slots: []).validate()) {
            XCTAssertEqual($0 as? BuzzLinkMedicationValidationError, .emptyPlan)
        }
        XCTAssertThrowsError(try makePlan(label: "1234567890123456789012345").validate())
        XCTAssertThrowsError(try makePlan(label: "   ").validate())
        XCTAssertThrowsError(try makePlan(label: "A\u{0001}B").validate())
        XCTAssertThrowsError(try makePlan(localTime: "24:00").validate())
        XCTAssertThrowsError(try makePlan(localTime: "8:00").validate())
        XCTAssertThrowsError(try makePlan(daysMask: 0).validate())
        XCTAssertThrowsError(try makePlan(daysMask: 128).validate())
        XCTAssertThrowsError(try makePlan(items: []).validate())
        let five = (0..<5).map { i in
            BuzzLinkMedicationItem(
                itemId: String(format: "%032x", i + 1), name: "药\(i)", dose: ""
            )
        }
        XCTAssertThrowsError(try makePlan(items: five).validate())
        let longDose = [BuzzLinkMedicationItem(
            itemId: "fedcba9876543210fedcba9876543210", name: "B", dose: "12345678901234567"
        )]
        XCTAssertThrowsError(try makePlan(items: longDose).validate())
        // 重复 ID（重复作为第二个 item 的 id）
        let dupItem = BuzzLinkMedicationItem(
            itemId: "fedcba9876543210fedcba9876543210", name: "C", dose: ""
        )
        let dup = makePlan(items: [
            BuzzLinkMedicationItem(itemId: "fedcba9876543210fedcba9876543210", name: "B", dose: ""),
            dupItem,
        ])
        XCTAssertThrowsError(try dup.validate())
        var badID = makePlan()
        badID.slots[0].slotId = "FEDCBA9876543210FEDCBA9876543210"
        XCTAssertThrowsError(try badID.canonicalJSONData())
        XCTAssertNil(MedicationPlanDigest.digest(of: badID))
    }

    func testCanonicalJSONEscapesQuotesAndBackslash() throws {
        let plan = makePlan(label: "A\"B\\C")
        let data = try plan.canonicalJSONData()
        let text = String(decoding: data, as: UTF8.self)
        XCTAssertTrue(text.contains(#""label":"A\"B\\C""#), text)
        let decoded = try JSONDecoder().decode(BuzzLinkMedicationPlan.self, from: data)
        XCTAssertEqual(decoded, plan)
        // 规范二进制长度前缀也按原始字节计（A " B \ C = 5 字节）
        let bytes = try XCTUnwrap(MedicationPlanDigest.canonicalBytes(for: plan))
        XCTAssertEqual(bytes[17], 5)
    }

    func testEventJSONDataFieldOrder() {
        let event = BuzzLinkMedicationEvent(
            eventId: "11111111111111111111111111111111",
            slotId: "0123456789abcdef0123456789abcdef",
            itemId: "fedcba9876543210fedcba9876543210",
            localDate: "2026-12-16",
            status: .taken,
            auto: false,
            revision: 1,
            updatedAtEpochMs: 1_797_350_700_000,
            updatedUtcOffsetMin: 480,
            origin: .studio,
            seq: 9
        )
        let withoutSeq = String(decoding: event.jsonData(includeSeq: false), as: UTF8.self)
        XCTAssertEqual(
            withoutSeq,
            #"{"eventId":"11111111111111111111111111111111","slotId":"0123456789abcdef0123456789abcdef","itemId":"fedcba9876543210fedcba9876543210","localDate":"2026-12-16","status":"taken","auto":false,"revision":1,"updatedAtEpochMs":1797350700000,"updatedUtcOffsetMin":480,"origin":"studio"}"#
        )
        let withSeq = String(decoding: event.jsonData(includeSeq: true), as: UTF8.self)
        XCTAssertTrue(withSeq.hasSuffix(#","seq":9}"#))
        // 解码回读
        let decoded = try? JSONDecoder().decode(BuzzLinkMedicationEvent.self, from: event.jsonData(includeSeq: true))
        XCTAssertEqual(decoded, event)
    }
}
