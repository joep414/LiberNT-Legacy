/*
 * PROJECT:     LiberNT Media Foundation
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hand the samples of one stream to several branches of a topology
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/*
 * Each output of a tee node gets every sample. A request of any output asks for the next sample, and the samples wait
 * for the outputs that did not ask yet. MF_TOPONODE_DISCARDABLE lists the indices of outputs that may go without some
 * samples. These don't set the pace, and miss the samples that they did not ask for in time.
 */

static void session_set_discardable_outputs(IMFTopologyNode *node, struct tee_output *outputs, DWORD count)
{
    UINT32 size, *indices, i;
    BOOL paced = FALSE;

    if (FAILED(IMFTopologyNode_GetAllocatedBlob(node, &MF_TOPONODE_DISCARDABLE, (UINT8 **)&indices, &size)))
        return;

    for (i = 0; i < size / sizeof(*indices); ++i)
    {
        if (indices[i] < count)
            outputs[indices[i]].discardable = TRUE;
        else
            WARN("Ignoring output index %u.\n", indices[i]);
    }
    CoTaskMemFree(indices);

    for (i = 0; i < count; ++i)
        paced |= outputs[i].connected && !outputs[i].discardable;

    /* Some output has to ask for samples. */
    for (i = 0; i < count && !paced; ++i)
    {
        outputs[i].discardable = FALSE;
        paced = outputs[i].connected;
    }
}

static HRESULT session_set_tee_outputs(struct topo_node *node)
{
    struct tee_output *outputs;
    IMFTopologyNode *down_node;
    DWORD count, input, i;
    HRESULT hr;

    if (FAILED(hr = IMFTopologyNode_GetOutputCount(node->node, &count)))
        return hr;
    if (!(outputs = calloc(max(count, 1), sizeof(*outputs))))
        return E_OUTOFMEMORY;

    for (i = 0; i < count; ++i)
    {
        list_init(&outputs[i].stream.samples);

        /* An optional branch that could not be resolved leaves its output without a connection. */
        if (SUCCEEDED(IMFTopologyNode_GetOutput(node->node, i, &down_node, &input)))
        {
            outputs[i].connected = TRUE;
            IMFTopologyNode_Release(down_node);
        }
    }

    session_set_discardable_outputs(node->node, outputs, count);

    node->u.tee.outputs = outputs;
    node->u.tee.output_count = count;
    return S_OK;
}

static void tee_node_flush(struct topo_node *node)
{
    unsigned int i;

    for (i = 0; i < node->u.tee.output_count; ++i)
    {
        struct tee_output *output = &node->u.tee.outputs[i];

        transform_stream_drop_events(&output->stream);
        output->stream.requests = 0;
        output->ended = FALSE;
    }
    node->u.tee.requested = FALSE;
    node->u.tee.ended = FALSE;
}

static BOOL tee_node_needs_sample(const struct topo_node *node)
{
    unsigned int i;

    if (node->u.tee.requested || node->u.tee.ended)
        return FALSE;

    for (i = 0; i < node->u.tee.output_count; ++i)
    {
        const struct tee_output *output = &node->u.tee.outputs[i];

        if (output->connected && !output->discardable && output->stream.requests
                && list_empty(&output->stream.samples))
            return TRUE;
    }

    return FALSE;
}

/* Returns whether there was something to deliver. */
static BOOL tee_node_deliver_output(struct media_session *session, struct topo_node *node, unsigned int index)
{
    struct tee_output *output = &node->u.tee.outputs[index];
    struct topo_node *down_node;
    IMFMediaEvent *event;
    MediaEventType type;
    DWORD input;
    HRESULT hr;

    if (!output->stream.requests)
        return FALSE;

    if (!(down_node = session_get_topo_node_output(session, node, index, &input)))
    {
        WARN("Failed to node %p/%u output.\n", node, index);
        return FALSE;
    }

    if (SUCCEEDED(transform_stream_pop_event(&output->stream, &event)))
    {
        if (SUCCEEDED(IMFMediaEvent_GetType(event, &type)) && type == MEMediaSample)
            output->stream.requests--;
        if (FAILED(hr = transform_stream_handle_event(session, &output->stream, down_node, input, event)))
            WARN("Failed to handle stream event, hr %#lx.\n", hr);
        IMFMediaEvent_Release(event);
        return TRUE;
    }

    if (!node->u.tee.ended || output->ended)
        return FALSE;

    output->ended = TRUE;
    output->stream.requests = 0;
    session_deliver_sample_to_node(session, down_node, input, NULL);
    return TRUE;
}

static HRESULT tee_node_process(struct media_session *session, struct topo_node *node)
{
    struct topo_node *up_node;
    BOOL progress = TRUE;
    HRESULT hr = S_OK;
    unsigned int i;
    DWORD output;

    /* Delivering a sample, or asking for one, may lead back here. The loop that is running already goes on with it,
     * so that every output gets its samples in order. */
    if (node->u.tee.busy)
        return S_OK;
    node->u.tee.busy = TRUE;

    while (SUCCEEDED(hr) && progress)
    {
        progress = FALSE;

        for (i = 0; i < node->u.tee.output_count; ++i)
        {
            if (tee_node_deliver_output(session, node, i))
                progress = TRUE;
        }

        if (progress || !tee_node_needs_sample(node))
            continue;

        if (!(up_node = session_get_topo_node_input(session, node, 0, &output)))
        {
            WARN("Failed to node %p input.\n", node);
            hr = MF_E_UNEXPECTED;
            break;
        }

        node->u.tee.requested = TRUE;
        if (FAILED(hr = session_request_sample_from_node(session, up_node, output)))
        {
            WARN("Failed to request sample from upstream node %p/%lu, hr %#lx.\n", up_node, output, hr);
            node->u.tee.requested = FALSE;
        }
        else
            progress = !node->u.tee.requested;
    }

    node->u.tee.busy = FALSE;
    return hr;
}

static HRESULT tee_node_request_sample(struct media_session *session, struct topo_node *node, DWORD index)
{
    struct tee_output *output;
    HRESULT hr;

    if (index >= node->u.tee.output_count)
        return MF_E_INVALIDINDEX;

    output = &node->u.tee.outputs[index];
    if (output->ended)
        return S_OK;

    output->stream.requests++;
    if (FAILED(hr = tee_node_process(session, node)) && output->stream.requests)
        output->stream.requests--;
    return hr;
}

static void tee_node_push_sample(struct media_session *session, struct topo_node *node, IMFSample *sample)
{
    unsigned int i;
    HRESULT hr;

    node->u.tee.requested = FALSE;
    if (!sample)
        node->u.tee.ended = TRUE;

    for (i = 0; sample && i < node->u.tee.output_count; ++i)
    {
        struct tee_output *output = &node->u.tee.outputs[i];

        if (!output->connected || (output->discardable && !output->stream.requests))
            continue;
        if (FAILED(hr = transform_stream_push_sample(&output->stream, sample)))
            WARN("Failed to queue sample, hr %#lx.\n", hr);
    }

    tee_node_process(session, node);
}

static HRESULT tee_node_handle_format_change(struct media_session *session, struct topo_node *node, IMFMediaType *media_type)
{
    unsigned int i;
    HRESULT hr;

    if (FAILED(hr = IMFTopologyNode_SetInputPrefType(node->node, 0, media_type)))
        return hr;

    /* The change takes effect on each output once the samples before it are gone. */
    for (i = 0; i < node->u.tee.output_count; ++i)
    {
        if (node->u.tee.outputs[i].connected
                && FAILED(hr = transform_stream_push_format_change(&node->u.tee.outputs[i].stream, media_type)))
            return hr;
    }

    /* The request that brought the change may still be without a sample. */
    node->u.tee.requested = FALSE;
    return tee_node_process(session, node);
}
