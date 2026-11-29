import Foundation

public actor TranscriptionCoordinator {
    private struct ActiveTask: Sendable {
        let token: UUID
        let requestID: UUID
        let provider: any TranscriptionProvider
        let task: Task<Void, Never>
    }

    private var active: ActiveTask?

    public init() {}

    @discardableResult
    public func run(
        provider: any TranscriptionProvider,
        request: TranscriptionRequest,
        onEvent: @escaping @Sendable (TranscriptionEvent) async -> Void
    ) async -> UUID {
        await cancelActive()
        let token = UUID()
        let stream = await provider.transcribe(request: request)
        let task = Task { [weak self] in
            do {
                for try await event in stream {
                    guard !Task.isCancelled else { return }
                    guard let self, await self.isActive(token: token) else { return }
                    await onEvent(event)
                }
            } catch {
                guard !Task.isCancelled else { return }
                guard let self, await self.isActive(token: token) else { return }
                let failure = (error as? TranscriptionError) ?? .unknown(error.localizedDescription)
                await onEvent(.failed(failure))
            }
            await self?.clear(token: token)
        }
        active = ActiveTask(token: token, requestID: request.id, provider: provider, task: task)
        return token
    }

    public func cancelAll() async {
        await cancelActive()
    }

    private func cancelActive() async {
        guard let current = active else { return }
        active = nil
        current.task.cancel()
        await current.provider.cancel(requestID: current.requestID)
    }

    private func isActive(token: UUID) -> Bool {
        active?.token == token
    }

    private func clear(token: UUID) {
        guard active?.token == token else { return }
        active = nil
    }
}
